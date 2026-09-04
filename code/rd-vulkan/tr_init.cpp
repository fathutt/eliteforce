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

// tr_init.c -- functions that are not called every frame

#include "tr_local.h"

#include <algorithm>
#include "tr_common.h"
#include "tr_WorldEffects.h"
#include "qcommon/MiniHeap.h"
#include "ghoul2/g2_local.h"
#include "tr_cache.h"

glconfig_t	glConfig;
glconfigExt_t glConfigExt;
glstate_t	glState;
window_t	vidWindow;
glstatic_t	gls;

cvar_t	*r_verbose;

cvar_t	*r_detailTextures;

cvar_t	*r_znear;
cvar_t	*r_zproj;

cvar_t	*r_skipBackEnd;


cvar_t	*r_inGameVideo;
cvar_t	*r_fastsky;
cvar_t	*r_drawSun;
cvar_t	*r_dynamiclight;
// rjr - removed for hacking

cvar_t	*r_lodbias;
cvar_t	*r_lodscale;

cvar_t	*r_norefresh;
cvar_t	*r_drawentities;
cvar_t	*r_drawworld;
cvar_t	*r_drawfog;
cvar_t	*r_volumetricFog;
cvar_t	*r_volumetricFogSamples;
cvar_t	*r_volumetricFogScale;
cvar_t	*r_speeds;
cvar_t	*r_fullbright;
cvar_t	*r_novis;
cvar_t	*r_nocull;
cvar_t	*r_facePlaneCull;
cvar_t	*r_cullRoofFaces; //attempted smart method of culling out upwards facing surfaces on roofs for automap shots -rww
cvar_t	*r_roofCullCeilDist; //ceiling distance cull tolerance -rww
cvar_t	*r_showcluster;
cvar_t	*r_nocurves;

cvar_t	*r_autoMap; //automap renderside toggle for debugging -rww
cvar_t	*r_autoMapBackAlpha; //alpha of automap bg -rww
cvar_t	*r_autoMapDisable; //don't calc it (since it's slow in debug) -rww

cvar_t	*r_surfaceSprites;
cvar_t	*r_surfaceWeather;

cvar_t	*r_windSpeed;
cvar_t	*r_windAngle;
cvar_t	*r_windGust;
cvar_t	*r_windDampFactor;
cvar_t	*r_windPointForce;
cvar_t	*r_windPointX;
cvar_t	*r_windPointY;


cvar_t	*r_ext_compressed_textures;
cvar_t	*r_ext_multitexture;
cvar_t	*r_ext_texture_env_add;
cvar_t	*r_ext_texture_filter_anisotropic;


cvar_t	*r_DynamicGlow;
cvar_t	*r_DynamicGlowAllStages;
cvar_t	*r_DynamicGlowIntensity;

cvar_t	*r_smartpicmip;
cvar_t	*r_imagePipe;
cvar_t	*r_imageThreads;
cvar_t	*r_lazyPipelines;


cvar_t	*r_texturebits;

cvar_t	*r_lightmap;
cvar_t	*r_distanceCull;
cvar_t	*r_vertexLight;
cvar_t	*r_uiFullScreen;
cvar_t	*r_shadows;


cvar_t	*r_flares;
//cvar_t	*r_flareSize;
//cvar_t	*r_flareFade;
//cvar_t	*r_flareCoeff;

cvar_t	*r_singleShader;
cvar_t	*r_colorMipLevels;
cvar_t	*r_picmip;
cvar_t	*r_showtris;
cvar_t	*r_neatsky;
cvar_t	*r_printShaders;
cvar_t	*r_debugStyle;
cvar_t	*r_vbo;
cvar_t	*r_showsky;
cvar_t	*r_dissolveType;
cvar_t	*r_dissolveFreeze;
cvar_t	*r_depthPrepass;
cvar_t	*r_softParticles;
cvar_t	*r_softParticleScale;
cvar_t	*r_softParticleNear;
cvar_t	*r_liquids;
cvar_t	*r_liquidWaveScale;
cvar_t	*r_liquidWaveSpeed;
cvar_t	*r_liquidNormalScale;
cvar_t	*r_liquidFresnel;
cvar_t	*r_liquidClarity;
cvar_t	*r_liquidFoam;
cvar_t	*r_liquidRefract;
cvar_t	*r_liquidBlur;
cvar_t	*r_liquidEdge;
cvar_t	*r_liquidCaustic;
cvar_t	*r_liquidSkyReflect;
cvar_t	*r_liquidSsr;
cvar_t	*r_weldModelNormals;
cvar_t	*r_weldModelNormalsAngle;
cvar_t	*r_shownormals;
cvar_t	*r_finish;
cvar_t	*r_clear;
cvar_t	*r_markcount;
cvar_t	*r_textureMode;

// The vertical sync setting, held here so the renderer can notice it change.
//
// Registered by the window layer under the same name; Cvar_Get hands back the
// one that already exists. The renderer needs the pointer because on Vulkan
// this is not a window property at all - the present mode is chosen when the
// swapchain is created - so applying it means rebuilding the swapchain, and
// noticing the change is the renderer's job. See RE_BeginFrame.
cvar_t	*r_swapIntervalRenderer;

// The three that decide how big the window is. Held here for the same reason as
// the one above: the window layer owns them, the renderer has to notice them
// move. They stopped being latched when the resize path was written.
cvar_t	*r_modeRenderer;
cvar_t	*r_customwidthRenderer;
cvar_t	*r_customheightRenderer;
cvar_t	*r_offsetFactor;
cvar_t	*r_offsetUnits;
cvar_t	*r_gamma;
cvar_t	*r_intensity;
cvar_t	*r_lockpvs;
cvar_t	*r_noportals;
cvar_t	*r_portalOnly;

cvar_t	*r_subdivisions;
cvar_t	*r_lodCurveError;



cvar_t	*r_overBrightBits;
cvar_t	*r_mapOverBrightBits;

cvar_t	*r_debugSurface;
cvar_t	*r_simpleMipMaps;

cvar_t	*r_showImages;
cvar_t	*r_keepImages;
cvar_t	*r_keepImagesMB;

cvar_t	*r_ambientScale;
cvar_t	*r_directedScale;
cvar_t	*r_entityMinLight;
cvar_t	*r_sunLight;
cvar_t	*r_sunLightWorld;
cvar_t	*r_debugLight;
cvar_t	*r_debugView;
cvar_t	*r_skyCubemap;
cvar_t	*r_debugSort;

cvar_t	*r_marksOnTriangleMeshes;

cvar_t	*cl_ratioFix;
cvar_t	*r_patchStitching;

// Vulkan
cvar_t	*r_defaultImage;
cvar_t	*r_device;
//cvar_t	*r_stencilbits;
// Defined by the platform layer, which reads it when it makes the window. Two
// definitions were fine while this was a module; inside the engine there is one,
// and R_Register still fetches it - Cvar_Get on an existing name hands back the
// same cvar.
extern cvar_t	*r_ext_multisample;
cvar_t	*r_ext_supersample;
cvar_t	*r_ext_alpha_to_coverage;
cvar_t	*r_hdr;
cvar_t	*r_ext_max_anisotropy;
cvar_t	*r_mapGreyScale;
cvar_t	*r_greyscale;
cvar_t	*r_dither;
cvar_t	*r_presentBits;
cvar_t	*r_bloom;
cvar_t	*r_bloom_threshold;
cvar_t	*r_bloom_intensity;
cvar_t	*r_bloom_threshold_mode;
cvar_t	*r_bloom_modulate; 
cvar_t	*r_renderWidth;
cvar_t	*r_renderHeight;
cvar_t	*r_renderScale;
extern cvar_t	*r_ignorehwgamma;

#ifdef HDR_DELUXE_LIGHTMAP
cvar_t	*r_deluxeMapping;
cvar_t	*r_deluxeSpecular;
#endif

#ifdef VK_DLIGHT_GPU
cvar_t	*r_dlightMethod;
#endif
#ifdef USE_PMLIGHT
cvar_t	*r_dlightMode;
cvar_t	*r_dlightScale;
cvar_t	*r_dlightIntensity;
cvar_t	*r_dlightFalloff;
cvar_t	*r_clusteredLights;
#endif
cvar_t	*r_dlightSaturation;
cvar_t	*r_uploadQueue;
cvar_t	*r_fakeLightVolumes;
cvar_t	*r_shadowMapSize;
cvar_t	*r_shadowMapLights;
cvar_t	*r_ambientOcclusion;
cvar_t	*r_aoRadius;
cvar_t	*r_aoStrength;
cvar_t	*r_aoAmount;
cvar_t	*r_aoSlices;
cvar_t	*r_aoSteps;
cvar_t	*r_aoHalf;
cvar_t	*r_aoDebug;
cvar_t	*r_shadowMap;
cvar_t	*r_shadowMapDebug;
cvar_t	*r_shadowMapBias;
cvar_t	*r_shadowMapPCF;
cvar_t	*r_shadowMapNormalOffset;
cvar_t	*r_sunShadow;
cvar_t	*r_sunShadowCascades;
cvar_t	*r_sunShadowLambda;
cvar_t	*r_sunShadowRange;
cvar_t	*r_sunShadowPad;
cvar_t	*r_headlight;
cvar_t	*r_headlightRadius;
cvar_t	*r_headlightOffset;
cvar_t	*r_headlightColor;
cvar_t	*r_toneMap;
cvar_t	*r_toneMapExposure;
cvar_t	*r_autoExposure;
cvar_t	*r_autoExposureKey;
cvar_t	*r_autoExposureSpeed;
cvar_t	*r_autoExposureMin;
cvar_t	*r_autoExposureMax;
cvar_t	*r_roundImagesDown;
cvar_t	*r_nomip;
#ifdef USE_VK_PBR
cvar_t	*r_refraction;
cvar_t	*r_refractionScale;
cvar_t	*r_refractionChromatic;
cvar_t  *r_baseNormalX;
cvar_t  *r_baseNormalY;
cvar_t  *r_baseParallax;
cvar_t  *r_baseSpecular;
#ifdef VK_CUBEMAP
cvar_t	*r_cubeMapping;
#endif
#ifdef VK_COMPUTE_NORMALMAP
cvar_t	*r_genNormalMaps;
#endif
#endif


// the limits apply to the sum of all scenes in a frame --
// the main view, all the 3D icons, etc
#define	DEFAULT_MAX_POLYS		600
#define	DEFAULT_MAX_POLYVERTS	3000
static cvar_t	*r_maxpolys;
static cvar_t	*r_maxpolyverts;
int		max_polys;
int		max_polyverts;

cvar_t	*r_modelpoolmegs; // unused

/*
Ghoul2 Insert Start
*/
#ifdef _DEBUG
#endif

cvar_t	*r_noServerGhoul2;
cvar_t	*r_Ghoul2AnimSmooth=0;
cvar_t	*r_Ghoul2UnSqashAfterSmooth=0;
cvar_t	*r_uiScale=0;
cvar_t	*r_Ghoul2UnSqash=0;
cvar_t	*r_Ghoul2NoLerp=0;
cvar_t	*r_Ghoul2NoBlend=0;
cvar_t	*r_Ghoul2TimeBase=0;
cvar_t	*r_Ghoul2BlendMultiplier=0;

cvar_t	*broadsword=0;
cvar_t	*broadsword_kickbones=0;
cvar_t	*broadsword_kickorigin=0;
cvar_t	*broadsword_playflop=0;
cvar_t	*broadsword_dontstopanim=0;
cvar_t	*broadsword_waitforshot=0;
cvar_t	*broadsword_smallbbox=0;
cvar_t	*broadsword_extra1=0;
cvar_t	*broadsword_extra2=0;

cvar_t	*broadsword_effcorr=0;
cvar_t	*broadsword_ragtobase=0;
cvar_t	*broadsword_dircap=0;

/*
Ghoul2 Insert End
*/

// The engine owns the language cvar; the string tables are its, not ours.
extern cvar_t *se_language;

cvar_t *r_screenshotJpegQuality;

// Vulkan
#include "vk_local.h"
Vk_Instance vk;
Vk_World	vk_world;

#if 0
#if !defined(__APPLE__)
PFNGLSTENCILOPSEPARATEPROC qglStencilOpSeparate;
#endif

PFNGLACTIVETEXTUREARBPROC qglActiveTextureARB;
PFNGLCLIENTACTIVETEXTUREARBPROC qglClientActiveTextureARB;
PFNGLMULTITEXCOORD2FARBPROC qglMultiTexCoord2fARB;
#if !defined(__APPLE__)
PFNGLTEXIMAGE3DPROC qglTexImage3D;
PFNGLTEXSUBIMAGE3DPROC qglTexSubImage3D;
#endif

PFNGLCOMBINERPARAMETERFVNVPROC qglCombinerParameterfvNV;
PFNGLCOMBINERPARAMETERIVNVPROC qglCombinerParameterivNV;
PFNGLCOMBINERPARAMETERFNVPROC qglCombinerParameterfNV;
PFNGLCOMBINERPARAMETERINVPROC qglCombinerParameteriNV;
PFNGLCOMBINERINPUTNVPROC qglCombinerInputNV;
PFNGLCOMBINEROUTPUTNVPROC qglCombinerOutputNV;

PFNGLFINALCOMBINERINPUTNVPROC qglFinalCombinerInputNV;
PFNGLGETCOMBINERINPUTPARAMETERFVNVPROC qglGetCombinerInputParameterfvNV;
PFNGLGETCOMBINERINPUTPARAMETERIVNVPROC qglGetCombinerInputParameterivNV;
PFNGLGETCOMBINEROUTPUTPARAMETERFVNVPROC qglGetCombinerOutputParameterfvNV;
PFNGLGETCOMBINEROUTPUTPARAMETERIVNVPROC qglGetCombinerOutputParameterivNV;
PFNGLGETFINALCOMBINERINPUTPARAMETERFVNVPROC qglGetFinalCombinerInputParameterfvNV;
PFNGLGETFINALCOMBINERINPUTPARAMETERIVNVPROC qglGetFinalCombinerInputParameterivNV;

PFNGLPROGRAMSTRINGARBPROC qglProgramStringARB;
PFNGLBINDPROGRAMARBPROC qglBindProgramARB;
PFNGLDELETEPROGRAMSARBPROC qglDeleteProgramsARB;
PFNGLGENPROGRAMSARBPROC qglGenProgramsARB;
PFNGLPROGRAMENVPARAMETER4DARBPROC qglProgramEnvParameter4dARB;
PFNGLPROGRAMENVPARAMETER4DVARBPROC qglProgramEnvParameter4dvARB;
PFNGLPROGRAMENVPARAMETER4FARBPROC qglProgramEnvParameter4fARB;
PFNGLPROGRAMENVPARAMETER4FVARBPROC qglProgramEnvParameter4fvARB;
PFNGLPROGRAMLOCALPARAMETER4DARBPROC qglProgramLocalParameter4dARB;
PFNGLPROGRAMLOCALPARAMETER4DVARBPROC qglProgramLocalParameter4dvARB;
PFNGLPROGRAMLOCALPARAMETER4FARBPROC qglProgramLocalParameter4fARB;
PFNGLPROGRAMLOCALPARAMETER4FVARBPROC qglProgramLocalParameter4fvARB;
PFNGLGETPROGRAMENVPARAMETERDVARBPROC qglGetProgramEnvParameterdvARB;
PFNGLGETPROGRAMENVPARAMETERFVARBPROC qglGetProgramEnvParameterfvARB;
PFNGLGETPROGRAMLOCALPARAMETERDVARBPROC qglGetProgramLocalParameterdvARB;
PFNGLGETPROGRAMLOCALPARAMETERFVARBPROC qglGetProgramLocalParameterfvARB;
PFNGLGETPROGRAMIVARBPROC qglGetProgramivARB;
PFNGLGETPROGRAMSTRINGARBPROC qglGetProgramStringARB;
PFNGLISPROGRAMARBPROC qglIsProgramARB;

PFNGLLOCKARRAYSEXTPROC qglLockArraysEXT;
PFNGLUNLOCKARRAYSEXTPROC qglUnlockArraysEXT;
#endif

bool g_bTextureRectangleHack = false;

void RE_SetLightStyle( int style, int color );
void RE_GetBModelVerts( int bmodelIndex, vec3_t *verts, vec3_t normal );

void R_Set2DRatio( void ) {
	if (cl_ratioFix->integer)
		tr.widthRatioCoef = ((float)(SCREEN_WIDTH * gls.windowHeight) / (float)(SCREEN_HEIGHT * gls.windowWidth));
	else
		tr.widthRatioCoef = 1.0f;

	if (tr.widthRatioCoef > 1)
		tr.widthRatioCoef = 1.0f;
}

/*
==============================================================================

						SCREEN SHOTS

==============================================================================
*/

/*
==================
RB_ReadPixels

Reads an image but takes care of alignment issues for reading RGB images.

Reads a minimum offset for where the RGB data starts in the image from
integer stored at pointer offset. When the function has returned the actual
offset was written back to address offset. This address will always have an
alignment of packAlign to ensure efficient copying.

Stores the length of padding after a line of pixels to address padlen

Return value must be freed with R_Hunk_FreeTempMemory()
==================
*/

byte *RB_ReadPixels( int x, int y, int width, int height, size_t *offset, int *padlen, int lineAlign )
{
	byte *buffer, *bufstart;
	int bufAlign, linelen;
	int packAlign = 1;

	linelen = width * 3;

	bufAlign = MAX(packAlign, 16); // for SIMD

	// Allocate a few more bytes so that we can choose an alignment we like
	//buffer = R_Hunk_AllocateTempMemory(padwidth * height + *offset + bufAlign - 1);
	buffer = (byte*)R_Hunk_AllocateTempMemory(width * height * 4 + *offset + bufAlign - 1);
	bufstart = (byte*)PADP((intptr_t)buffer + *offset, bufAlign);

	vk_read_pixels(bufstart, width, height);

	*offset = bufstart - buffer;
	*padlen = PAD(linelen, packAlign) - linelen;

	return buffer;
}

/*
==================
RE_GetScreenShot

A small RGBA picture of the frame on screen, for the save game to embed.

The 4x3 box filter is not a general resample: it takes exactly twelve source
pixels per destination pixel, which is what makes the fixed thumbnail size the
save game wants out of any video mode. The rows come back bottom-up, as they do
from the screenshot path, and are flipped on the way out.
==================
*/
void RE_GetScreenShot( byte *buffer, int w, int h )
{
	size_t	offset = 0, memcount;
	int		padlen;

	if ( !buffer || w <= 0 || h <= 0 ) {
		return;
	}

	byte *source = RB_ReadPixels( 0, 0, glConfig.vidWidth, glConfig.vidHeight, &offset, &padlen, 0 );
	memcount = (size_t)( glConfig.vidWidth * 3 + padlen ) * glConfig.vidHeight;

	const float xScale = glConfig.vidWidth / ( 4.0f * w );
	const float yScale = glConfig.vidHeight / ( 3.0f * h );

	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			int r = 0, g = 0, b = 0;

			for ( int yy = 0; yy < 3; yy++ ) {
				for ( int xx = 0; xx < 4; xx++ ) {
					const byte *src = source + offset + 3 *
						( glConfig.vidWidth * (int)( ( y * 3 + yy ) * yScale ) + (int)( ( x * 4 + xx ) * xScale ) );
					r += src[0];
					g += src[1];
					b += src[2];
				}
			}

			byte *dst = buffer + 4 * ( ( h - y - 1 ) * w + x );
			dst[0] = (byte)( r / 12 );
			dst[1] = (byte)( g / 12 );
			dst[2] = (byte)( b / 12 );
			dst[3] = 255;
		}
	}

	R_Hunk_FreeTempMemory( source );
}

/*
==================
R_TakeScreenshot
==================
*/
void R_TakeScreenshot( int x, int y, int width, int height, char *fileName ) {
	byte *allbuf, *buffer;
	byte *srcptr, *destptr;
	byte *endline, *endmem;
	byte temp;

	int linelen, padlen;
	size_t offset = 18, memcount;

	allbuf = RB_ReadPixels(x, y, width, height, &offset, &padlen, 0);
	buffer = allbuf + offset - 18;

	Com_Memset (buffer, 0, 18);
	buffer[2] = 2;		// uncompressed type
	buffer[12] = width & 255;
	buffer[13] = width >> 8;
	buffer[14] = height & 255;
	buffer[15] = height >> 8;
	buffer[16] = 24;	// pixel size

	// swap rgb to bgr and remove padding from line endings
	linelen = width * 3;

	srcptr = destptr = allbuf + offset;
	endmem = srcptr + (linelen + padlen) * height;

	while(srcptr < endmem)
	{
		endline = srcptr + linelen;

		while(srcptr < endline)
		{
			temp = srcptr[0];
			*destptr++ = srcptr[2];
			*destptr++ = srcptr[1];
			*destptr++ = temp;

			srcptr += 3;
		}

		// Skip the pad
		srcptr += padlen;
	}

	memcount = linelen * height;

	FS_WriteFile(fileName, buffer, memcount + 18);

	R_Hunk_FreeTempMemory(allbuf);
}

/*
==================
R_TakeScreenshotPNG
==================
*/
void R_TakeScreenshotPNG( int x, int y, int width, int height, char *fileName ) {
	byte *buffer=NULL;
	size_t offset=0;
	int padlen=0;

	buffer = RB_ReadPixels( x, y, width, height, &offset, &padlen, 0);
	RE_SavePNG( fileName, buffer, width, height, 3 );
	R_Hunk_FreeTempMemory( buffer );
}

/*
==================
R_TakeScreenshotJPEG
==================
*/
void R_TakeScreenshotJPEG( int x, int y, int width, int height, char *fileName ) {
	byte *buffer;
	size_t offset = 0, memcount;
	int padlen;

	buffer = RB_ReadPixels(x, y, width, height, &offset, &padlen, 0);
	memcount = (width * 3 + padlen) * height;

	RE_SaveJPG(fileName, r_screenshotJpegQuality->integer, width, height, buffer + offset, padlen);
	R_Hunk_FreeTempMemory(buffer);
}

/*
==================
R_ScreenshotFilename
==================
*/
void R_ScreenshotFilename( char *buf, int bufSize, const char *ext ) {
	time_t rawtime;
	char timeStr[32] = {0}; // should really only reach ~19 chars

	time( &rawtime );
	strftime( timeStr, sizeof( timeStr ), "%Y-%m-%d_%H-%M-%S", localtime( &rawtime ) ); // or gmtime

	Com_sprintf( buf, bufSize, "screenshots/shot%s.%s", timeStr, ext );
}

/*
====================
R_LevelShot

levelshots are specialized 256*256 thumbnails for
the menu system, sampled down from full screen distorted images
====================
*/
#define LEVELSHOTSIZE 256
static void R_LevelShot( void ) {
	char		checkname[MAX_OSPATH];
	byte		*buffer;
	byte		*source, *allsource;
	byte		*src, *dst;
	size_t		offset = 0;
	int			padlen;
	int			x, y;
	int			r, g, b;
	float		xScale, yScale;
	int			xx, yy;

	Com_sprintf( checkname, sizeof(checkname), "levelshots/%s.tga", tr.world->baseName );

	allsource = RB_ReadPixels(0, 0, gls.captureWidth, gls.captureHeight, &offset, &padlen, 0);
	source = allsource + offset;

	buffer = (byte *)R_Hunk_AllocateTempMemory(LEVELSHOTSIZE * LEVELSHOTSIZE*3 + 18);
	Com_Memset (buffer, 0, 18);
	buffer[2] = 2;		// uncompressed type
	buffer[12] = LEVELSHOTSIZE & 255;
	buffer[13] = LEVELSHOTSIZE >> 8;
	buffer[14] = LEVELSHOTSIZE & 255;
	buffer[15] = LEVELSHOTSIZE >> 8;
	buffer[16] = 24;	// pixel size

	// resample from source
	xScale = glConfig.vidWidth / (4.0*LEVELSHOTSIZE);
	yScale = glConfig.vidHeight / (3.0*LEVELSHOTSIZE);
	for ( y = 0 ; y < LEVELSHOTSIZE ; y++ ) {
		for ( x = 0 ; x < LEVELSHOTSIZE ; x++ ) {
			r = g = b = 0;
			for ( yy = 0 ; yy < 3 ; yy++ ) {
				for ( xx = 0 ; xx < 4 ; xx++ ) {
					src = source + 3 * ( glConfig.vidWidth * (int)( (y*3+yy)*yScale ) + (int)( (x*4+xx)*xScale ) );
					r += src[0];
					g += src[1];
					b += src[2];
				}
			}
			dst = buffer + 18 + 3 * ( y * LEVELSHOTSIZE + x );
			dst[0] = b / 12;
			dst[1] = g / 12;
			dst[2] = r / 12;
		}
	}

	FS_WriteFile( checkname, buffer, LEVELSHOTSIZE * LEVELSHOTSIZE*3 + 18 );

	R_Hunk_FreeTempMemory( buffer );
	R_Hunk_FreeTempMemory( allsource );

	vk_debug("[skipnotify]Wrote %s\n", checkname );
}

void R_ScreenShot_f ( void ) {
	char checkname[MAX_OSPATH] = {0};
	qboolean silent = qfalse;
	int			typeMask;
	const char *ext;

	if (WIN_VK_IsMinimized() && !R_CanMinimize()) {
		CL_RefPrintf(PRINT_WARNING, "WARNING: unable to take screenshot when minimized because FBO is not available/enabled.\n");
		return;
	}

	if ( !strcmp( Cmd_Argv(1), "levelshot" ) ) {
		R_LevelShot();
		return;
	}

	if (Q_stricmp(Cmd_Argv(0), "screenshot_tga") == 0) {
		typeMask = SCREENSHOT_TGA;
		ext = "tga";
	}
	else if (Q_stricmp(Cmd_Argv(0), "screenshot_png") == 0) {
		typeMask = SCREENSHOT_PNG;
		ext = "png";
	}
	else {
		typeMask = SCREENSHOT_JPG;
		ext = "jpg";
	}

	// check if already scheduled
	if (backEnd.screenshotMask & typeMask)
		return;

	if ( !strcmp( Cmd_Argv(1), "silent" ) )
		silent = qtrue;

	if ( Cmd_Argc() == 2 && !silent ) {
		// explicit filename
		Com_sprintf( checkname, sizeof( checkname ), "screenshots/%s.%s", Cmd_Argv( 1 ), ext );
	}
	else {
		// timestamp the filename
		R_ScreenshotFilename( checkname, sizeof( checkname ), ext );

		if ( S_FileExists( checkname ) ) {
			vk_debug("ScreenShot: Couldn't create a file\n" );
			return;
 		}
	}

	// we will make the screenshot right at the end of RE_EndFrame()
	backEnd.screenshotMask |= typeMask;
	if (typeMask == SCREENSHOT_JPG) {
		backEnd.screenShotJPGsilent = silent;
		Q_strncpyz(backEnd.screenshotJPG, checkname, sizeof(backEnd.screenshotJPG));
	}
	else if (typeMask == SCREENSHOT_PNG) {
		backEnd.screenShotPNGsilent = silent;
		Q_strncpyz(backEnd.screenshotPNG, checkname, sizeof(backEnd.screenshotPNG));
	}
	else {
		backEnd.screenShotTGAsilent = silent;
		Q_strncpyz(backEnd.screenshotTGA, checkname, sizeof(backEnd.screenshotTGA));
	}
}

/*
==================
RB_TakeVideoFrameCmd
==================
*/
// Video capture. Multiplayer records the framebuffer to an AVI through
// CL_WriteAVIVideoFrame; single-player has no writer to hand it to and never
// had the feature, so this is not adapted - it is left out until the engine
// side exists. See the project backlog.

void R_RemapSkyShader_f ( void ) {
	int num;

	if (Cmd_Argc() != 2 || !strlen(Cmd_Argv(1))) {
		vk_debug("Usage: /remapSky <new>\n");
		return;
	}

	for (num = 0; num < tr.numShaders; num++) {
		if (tr.shaders[num]->sky)
		{
			R_RemapShader(tr.shaders[num]->name, Cmd_Argv(1), NULL);
		}
	}
}

void R_ClearRemaps_f( void ) {
	int num;

	for (num = 0; num < tr.numShaders; num++) {
		tr.shaders[num]->remappedShader = NULL;
	}
}

// THE LIGHTING, ONE TERM AT A TIME
//
// The physically based shader computes a dozen intermediate quantities and
// shows none of them; what reaches the screen is their sum, and a sum is the
// one thing you cannot debug by looking at it. Every question of the form "is
// this too bright because the ambient is wrong, or because the specular is, or
// because the normal map is upside down" has the same answer today, which is a
// guess.
//
// It is worth a push constant on every draw because of what a wrong guess costs
// here: this project is built in one place and run in another, and a round trip
// is hours. Six screenshots from one run beat six builds.
//
// The list is upstream's, from JKSunny's inspector branch, minus the ImGui it
// was wired to. See the project's upstream survey.
static const char *debugViewNames[] = {
	"off",
	"diffuse", "specular", "roughness", "ao",
	"normals", "normalmap", "lightdir", "viewdir", "tangents",
	"lightcolor", "ambient", "reflectance", "attenuation",
	"halfangle", "fd", "fs",
	"ne", "nl", "lh", "nh", "vh",
	"ibl"
};

static void R_DebugView_f( void ) {
	size_t i;

	if ( Cmd_Argc() < 2 ) {
		CL_RefPrintf( PRINT_ALL, "usage: debugview <name|number>, currently %s\n",
			( r_debugView->integer > 0 && r_debugView->integer < (int)ARRAY_LEN( debugViewNames ) )
				? debugViewNames[ r_debugView->integer ] : "off" );

		for ( i = 0; i < ARRAY_LEN( debugViewNames ); i++ )
			CL_RefPrintf( PRINT_ALL, "  %2u  %s\n", (unsigned)i, debugViewNames[i] );

		// How many, as a number the bench can hold against its own list. The
		// lane that photographs every view names them one by one, in a shell
		// script, and a twenty-third view added here would otherwise be
		// uncovered without anything saying so.
		CL_RefPrintf( PRINT_ALL, "debugview: %u view(s) besides off\n",
			(unsigned)( ARRAY_LEN( debugViewNames ) - 1 ) );

		return;
	}

	// By name as well as by number, and that is not decoration either: a number
	// has to be looked up in a table that is not in front of whoever is running
	// the build, and "debugview roughness" survives being relayed through a chat
	// message intact.
	for ( i = 0; i < ARRAY_LEN( debugViewNames ); i++ ) {
		if ( !Q_stricmp( Cmd_Argv( 1 ), debugViewNames[i] ) ) {
			Cvar_Set( "r_debugView", va( "%u", (unsigned)i ) );
			CL_RefPrintf( PRINT_ALL, "debugview: %s\n", debugViewNames[i] );
			return;
		}
	}

	i = (size_t)atoi( Cmd_Argv( 1 ) );
	if ( i >= ARRAY_LEN( debugViewNames ) ) {
		CL_RefPrintf( PRINT_ALL, "debugview: no such view \"%s\"\n", Cmd_Argv( 1 ) );
		return;
	}

	Cvar_Set( "r_debugView", va( "%u", (unsigned)i ) );
	CL_RefPrintf( PRINT_ALL, "debugview: %s\n", debugViewNames[i] );
}

/*
==================
R_Dissolve_f

Start a screen wipe now, without waiting for a level to finish loading.

The wipe normally begins at the end of a level load, so seeing one means loading
a level and being quick. With r_dissolveFreeze this holds any wipe still, in any
scene, for as long as it takes to look at it.

What it cannot do is make a wipe visible where there is nothing to wipe between.
The old screen it captures is the screen as it is now, so a wipe started from the
console with nothing else changing blends a picture against itself and shows
nothing at all - correctly. Change the view, or the level, between the capture
and the look.
==================
*/
static void R_Dissolve_f( void )
{
	if ( !RE_InitDissolve( qfalse ) ) {
		CL_RefPrintf( PRINT_ALL, "dissolve: could not start\n" );
	}
}

typedef struct consoleCommand_s {
	const char	*cmd;
	xcommand_t	func;
} consoleCommand_t;

static consoleCommand_t	commands[] = {
	{ "imagelist",			R_ImageList_f },
	{ "shaderlist",			R_ShaderList_f },
	{ "skinlist",			R_SkinList_f },
	{ "dissolve",			R_Dissolve_f },
	{ "fontlist",			R_FontList_f },
	{ "screenshot",			R_ScreenShot_f },
	{ "screenshot_png",		R_ScreenShot_f },
	{ "screenshot_tga",		R_ScreenShot_f },
	{ "gfxinfo",			GfxInfo_f },
	{ "r_we",				R_WorldEffect_f },
	//{ "imagecacheinfo",		RE_RegisterImages_Info_f },
	{ "modellist",			R_Modellist_f },
	//{ "modelcacheinfo",		RE_RegisterModels_Info_f },
	{ "r_cleardecals",		RE_ClearDecals },
	{ "remapSky",			R_RemapSkyShader_f },
	{ "clearRemaps",		R_ClearRemaps_f },
	{ "vkinfo",				vk_info_f },
	{ "debugview",			R_DebugView_f }
};

static const size_t numCommands = ARRAY_LEN( commands );

#ifdef _DEBUG
#define MIN_PRIMITIVES -1
#else
#define MIN_PRIMITIVES 0
#endif
#define MAX_PRIMITIVES 3

/*
===============
R_AdoptLegacyCvar

Carry a value written under an old cvar name over to the one we register now.

Renaming a cvar to match the rest of the family is only half the job: whatever
is already in the user's config keeps the old name, and without this the
setting would quietly stop working - the same defect in different clothes as
the one the rename is fixing. Read once at startup, and only when the new name
is still at its default, so an explicit new setting always wins.
===============
*/
static void R_AdoptLegacyCvar( const char *oldName, cvar_t *current )
{
	const char *legacy;

	if ( current == NULL )
		return;

	legacy = Cvar_VariableString( oldName );
	if ( legacy == NULL || legacy[0] == '\0' )
		return;

	if ( strcmp( legacy, current->resetString ) == 0 )
		return;	// old name is at its default too, nothing to carry

	if ( strcmp( current->string, current->resetString ) != 0 )
		return;	// new name was set explicitly, leave it alone

	CL_RefPrintf( PRINT_ALL, "%s has been renamed to %s, carrying the value over\n",
		oldName, current->name );

	Cvar_Set( current->name, legacy );
}

/*
===============
R_Register

Two hundred and twenty-five settings, written down rather than executed.

This was 653 lines of one statement per setting, and the shape of every one of
them was the same: a Cvar_Get, sometimes a Cvar_CheckRange under it, sometimes
a modified flag cleared afterwards. Written as code, that shape is invisible -
what the reader sees is six hundred lines of assignments, and a row that is
subtly wrong (a range attached to the cvar above it, a flag word carried down
from a neighbour by copy-paste) reads exactly like a row that is right.

tools/ci/check_cvars.py was already having to parse this file to answer
questions about names and defaults across two games, which is the tell: the
data was tabular before this change, it just was not written that way.

The comments stay where they were, next to the setting they explain.
===============
*/

// One setting. The range is optional: a row that leaves rangeMin and rangeMax
// both at zero gets no Cvar_CheckRange at all, which is not the same thing as a
// range that permits everything - the second would clamp, and clamping a value
// nobody meant to bound is how a setting silently stops reaching its old value.
typedef struct {
	cvar_t		**dst;			// where the handle goes; NULL for a name registered for its own sake
	const char	*name;
	const char	*value;
	int			flags;
	const char	*description;

	float		rangeMin;
	float		rangeMax;
	qboolean	rangeIntegral;
} cvarDef_t;

void R_Register( void )
{
	// Registered here rather than declared in a header because the engine owns
	// it and the renderer only reads it; see the note where it is used.
	extern cvar_t *com_buildScript;

	static const cvarDef_t cvars[] = {
		//FIXME: lol badness
		{ &se_language, "se_language", "english", CVAR_ARCHIVE | CVAR_NORESTART, "" },
		//
		// latched and archived variables
		//
		{ &r_neatsky, "r_neatsky", "0", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"no mipmapping and no picmip on the sky, which is where the seam between skybox faces comes from" },

		// A lever, not a feature. When a defect shows up on a machine we do not
		// have, "turn this off and try again" halves the search space in one line -
		// and vk_init.cpp had this nailed to qtrue, so there was nothing to turn
		// off. Upstream keeps it as a cvar.
		//
		// r_fbo, which Quake3e also exposes, is deliberately NOT here: the only
		// branch that would render straight to the swapchain lives inside an
		// "#if 0" in vk_frame.cpp, so the knob would accept a value and not do what
		// its name says. A dead knob is worse than an absent one.
		{ &r_vbo, "r_vbo", "1", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"keep world, Ghoul2 and mdv geometry in vertex buffers" },
		// Latched, because the staging command buffer and both semaphores are made
		// with the device. See the note beside vk.useUploadQueue in vk_local.h for
		// why this is a cvar rather than a build option: the one person who can
		// reproduce the fault it exists to test installs an artifact and does not
		// build.
		// The curve can be changed at any moment - it rides on a pipeline, and
		// pipelines are rebuilt when it is - but the image it needs is an
		// attachment, so whether the machinery exists at all is settled at startup.
		// That is why the target is made whenever r_toneMap is non-zero at launch
		// and the curve is free to move afterwards.
		// ACES, AND ON. Measured on retail hoth2 - the one map in the eight
		// whose view is the same every run - on top of a linear working space,
		// which is the only place this question can be asked. The frame is
		// sampled whole; sd is how far the picture is from being one flat tone,
		// which is the thing the complaints were about:
		//
		//   no curve      mean 103   sd 44   B/R 1.291
		//   ACES x1       mean 128   sd 49   B/R 1.146
		//   ACES x2       mean 175   sd 57   B/R 1.069
		//   ACES x3       mean 196   sd 57   B/R 1.042
		//   Hable x2      mean  63   sd 25   B/R 1.213
		//   Hable x4      mean 104   sd 38   B/R 1.166
		//
		// ACES beats Hable at every exposure in that table - more contrast, less
		// colour cast, and Hable needs twice the light for less picture. A curve
		// is not optional here: without one the frame is clipped at one on the
		// way out, which is the same loss the lightmap loader used to inflict,
		// one pass later.
		{ &r_toneMap, "r_toneMap", "2", CVAR_ARCHIVE_ND,
			"tone curve between the scene and the interface: 0 none, 1 Hable (Uncharted 2), 2 ACES fitted",
			0, 2, qtrue },
		// ONE, AND NOT THE TWO THAT TABLE POINTS AT, and the reason is that
		// the table was measured against a different pipeline. Every row in it
		// was taken while R_ColorShiftLightingFloats still normalised the
		// lightmap at load - nine texels in ten on the academy maps divided
		// back down to the ceiling - so the exposure that looked best was the
		// one paying back what the loader had just thrown away. The loader does
		// not throw it away any more, in the same change that turns this curve
		// on, and applying the compensation as well would be counting the same
		// light twice.
		//
		// One is the neutral choice rather than a second guess: the curve, and
		// no thumb on the scale. It is also what the fixture needs to be able to
		// measure anything - at two, the one model here whose colour depends on
		// its normals sits entirely in the curve's shoulder and its shading
		// spans 21 shades where the check asks for 30; at one it spans about
		// fifty. That is not the fixture being fussy, it is what "everything is
		// in the shoulder" looks like when something tries to measure it.
		//
		// This number wants re-measuring on retail maps on real hardware, the
		// way the table above was, now that the loader has stopped clipping.
		// The knob is here and archived for exactly that.
		{ &r_toneMapExposure, "r_toneMapExposure", "1", CVAR_ARCHIVE_ND,
			"multiplier on light before the tone curve",
			0.05f, 16, qfalse },

		// Automatic exposure: the multiplier above, worked out from how bright the
		// frame actually was rather than typed in. Off by default while the curve
		// itself is, because a multiplier applied to no curve is a brightness
		// slider with a confusing name.
		// ON, and until 30 August it was off - which is the whole of PBR-50.
		//
		// Everything under this switch was written and finished: the frame is
		// blitted down to one pixel through a mip chain, that pixel comes back
		// to the CPU a frame or two later, and the exposure approaches middle
		// grey over its own key at r_autoExposureSpeed per second of REAL time,
		// clamped either side. Nothing was missing but the default, and a
		// switch nobody remembers to turn on has not been evaluated - it has
		// been shelved.
		//
		// Measured before flipping it, with a probe on the readback itself,
		// because the lane that covers this varies the KEY and not the SCENE
		// and says so: the fixture is a white room, the exposure sits on its
		// lower clamp there, and a check that only ever sees a value on its
		// clamp is satisfied by a constant. Changing the scene instead:
		//
		//   brighter scene   measured 0.8262   exposure -> 0.250
		//   darker scene     measured 0.3062   exposure -> 0.588
		//   brighter again   measured 0.8262   exposure -> 0.250
		//
		// It follows the scene, in both directions, and it takes a few seconds
		// about it. That is the thing that was asked for - the eye adjusting
		// when you look away from a bright sky and back.
		//
		// THE BENCH PINS IT OFF, and that is deliberate rather than a
		// contradiction. An adapting exposure moves every frame in every lane,
		// which is ninety recorded numbers changing to say one thing. A check
		// pins what it is not about; see the note beside the seam check, which
		// pins the exposure for the same reason from the other side.
		{ &r_autoExposure, "r_autoExposure", "1", CVAR_ARCHIVE_ND,
			"set the tone curve's exposure from the brightness of the frame",
			0, 1, qtrue },
		// Middle grey. 0.18 is where photography puts it and where every key-value
		// mapping since has started.
		{ &r_autoExposureKey, "r_autoExposureKey", "0.18", CVAR_ARCHIVE_ND,
			"the average brightness the exposure aims for",
			0.01f, 1, qfalse },
		// Per second, not per frame: a bench at thirty and a machine at two hundred
		// have to adapt at the same speed or the number measures the frame rate.
		{ &r_autoExposureSpeed, "r_autoExposureSpeed", "2", CVAR_ARCHIVE_ND,
			"how fast the exposure follows the scene, per second",
			0.05f, 100, qfalse },
		// What stops a black room being amplified into noise and a white one from
		// disappearing.
		{ &r_autoExposureMin, "r_autoExposureMin", "0.25", CVAR_ARCHIVE_ND, "lower clamp on the auto-exposure multiplier applied to scene colour", 0.01f, 16, qfalse },
		{ &r_autoExposureMax, "r_autoExposureMax", "4", CVAR_ARCHIVE_ND, "upper clamp on the auto-exposure multiplier applied to scene colour", 0.01f, 64, qfalse },

		// The shadow map is an attachment, so its size is fixed when attachments
		// are made - and attachments are exactly what the TARGETS rung rebuilds.
		// Not latched any more: RE_BeginFrame notices this and calls
		// vk_set_shadowmap and vk_restart_swapchain, which is one image and the
		// passes that name it instead of the device, every texture, the
		// interface, the client game and a level reload.
		//
		// The range here is what the MENU offers. It is not the clamp: the clamp
		// is in vk_set_shadowmap, because the console can set any number and the
		// ceiling belongs to the device rather than to the slider.
		// AMBIENT OCCLUSION, and there was none before this: the only shading
		// term in this renderer that answered "how enclosed is this point" was
		// the occlusion channel of a material's packed texture, which is baked
		// into the art and absent from most retail materials. See PBR-22.
		//
		// TARGETS rung for the switch, because what it decides is an
		// attachment; the rest are read in the frame and cost nothing to
		// change.
		{ &r_ambientOcclusion, "r_ambientOcclusion", "1", CVAR_ARCHIVE_ND,
			"screen-space ambient occlusion computed from the depth buffer", 0, 1, qtrue },

		// IN WORLD UNITS, and this game's units are not the ones the technique
		// was published in. A player here is 64 units tall, so a metre is about
		// twenty-eight of them.
		//
		// A quarter of a metre is about seven here, and eight is what the same
		// question was answered with on the other tree from a list of three -
		// so it is a value with an opinion behind it rather than a guess, and
		// it stays until the same eye says otherwise on this one.
		//
		// It is a CONTACT radius, and worth knowing as such: at four hundred
		// units - the far wall of a large room - eight units of world is a band
		// two pixels deep on the screen. The bench sets its own radius for that
		// reason and says so; what the default should be is not a question a
		// check can answer.
		//
		// The range goes wide because what looks right is a matter for the eye.
		{ &r_aoRadius, "r_aoRadius", "8", CVAR_ARCHIVE_ND,
			"how far, in world units, a surface may be and still occlude", 1, 128, qfalse },

		// The exponent on the finished term. One is the integral as it is and
		// everything else is taste - which is why it is a separate number from
		// the radius: one changes what is measured, the other how it is shown.
		{ &r_aoStrength, "r_aoStrength", "1", CVAR_ARCHIVE_ND,
			"exponent on the occlusion term; 1 is the integral as computed", 0.1f, 4, qfalse },

		// HOW MUCH OF IT REACHES THE FRAME, which is a different question from
		// either of the two above and the only one of the three that is a mix.
		//
		// r_aoRadius changes what is measured and r_aoStrength changes the
		// shape of what was measured; this one mixes the finished term towards
		// one. At nought the picture is the picture with the feature off, to
		// the byte - which is what makes it a setting a player can turn down
		// rather than a second switch.
		{ &r_aoAmount, "r_aoAmount", "1", CVAR_ARCHIVE_ND,
			"how much of the occlusion term is multiplied into the frame", 0, 1, qfalse },

		{ &r_aoSlices, "r_aoSlices", "3", CVAR_ARCHIVE_ND,
			"how many planes the hemisphere is cut into", 1, 16, qtrue },
		{ &r_aoSteps, "r_aoSteps", "6", CVAR_ARCHIVE_ND,
			"how many samples along each plane", 1, 32, qtrue },

		// AT HALF THE WIDTH AND HALF THE HEIGHT, which is a quarter of the
		// work, and on by default.
		//
		// Occlusion is a LOW-FREQUENCY quantity: it is an integral over a
		// hemisphere and what it varies with is the shape of the room, not the
		// detail on the walls. So it survives being computed small and
		// stretched back out, in a way that a picture of the room would not -
		// and the saving is the whole pass, the twenty-five-tap blur included.
		//
		// TARGETS, because what it decides is the size of an attachment. Off,
		// the term is computed at the size of the frame and nothing else about
		// it changes; the shader is handed the ratio and does the same
		// arithmetic either way.
		{ &r_aoHalf, "r_aoHalf", "1", CVAR_ARCHIVE_ND,
			"compute the occlusion term at half the width and height", 0, 1, qtrue },

		// NOT DEBUG CLUTTER, A WAY OF WORKING. A term multiplied into a frame
		// is a term nobody can read: three of the four wrong places the dynamic
		// light's colour was put looked entirely convincing in a finished frame
		// and were obviously wrong on their own.
		{ &r_aoDebug, "r_aoDebug", "0", CVAR_CHEAT,
			"draw the occlusion term instead of the frame", 0, 1, qtrue },

		{ &r_shadowMapSize, "r_shadowMapSize", "1024", CVAR_ARCHIVE_ND,
			"resolution of the shadow map, one side in pixels",
			256, 4096, qtrue },

		// HOW MANY LIGHTS CAST AT ONCE, and until PBR-24 the answer was one and
		// there was no setting because there was nothing to set.
		//
		// The atlas held six tiles and was refilled for each light in turn, so
		// the light being drawn was always the light in the image. That works
		// when the lights are drawn one pass each and cannot work at all when
		// they are summed in a single fragment shader - so the atlas grew rows,
		// one light per pair of them, and this says how many.
		//
		// Two by default because it is a size: at a tile of 1024 and a 32-bit
		// depth format each light is 24 MB. The lights that get no slot light
		// without a shadow, which is what every light past the first did before
		// this existed.
		{ &r_shadowMapLights, "r_shadowMapLights", "2", CVAR_ARCHIVE_ND,
			"how many dynamic lights can cast a shadow in the same frame",
			1, MAX_SHADOW_LIGHTS, qtrue },

		// Whether the map is FILLED, which is not whether it exists. The image and
		// its render pass are made unconditionally - an attachment whose existence
		// depends on a cvar is an attachment no lane can measure, because a lane
		// comparing "on" against "off" needs both inside one run. This is the lever
		// that lane pulls.
		{ &r_shadowMap, "r_shadowMap", "1", CVAR_ARCHIVE_ND,
			"render depth from each dynamic light into the shadow map",
			0, 1, qtrue },

		// In WORLD UNITS, not in clip depth. The comparison is done after undoing
		// the projection precisely so that this number means the same thing at the
		// far end of a room as it does under the lamp; see shadowFactor in
		// light_frag.tmpl. Two units is about an inch and a half in this game's
		// scale, which is under the thickness of anything in it.
		{ &r_shadowMapBias, "r_shadowMapBias", "2", CVAR_ARCHIVE_ND,
			"how far in front of a surface the shadow test starts, in world units",
			0, 64, qfalse },
		// The ceiling is 64 and it is deliberately low: this is a distance in world
		// units and anything a person would call thick in this game is under it, so a
		// value past that is a typo rather than a setting. Noted because it makes the
		// obvious mutation - set the bias enormous, expect no shadows - come back
		// green: the clamp catches it first.

		// The filter radius, in TEXELS of the shadow map rather than in pixels of
		// the screen or in world units. That is the unit the aliasing is in: what
		// makes a shadow edge look like a staircase is the map's resolution, so the
		// number that softens it has to be measured against the map.
		//
		// Zero is a single tap, and it is kept reachable on purpose - the lane needs
		// both halves inside one run, and a hard edge is also the honest reference
		// for measuring what the filter did.
		{ &r_shadowMapPCF, "r_shadowMapPCF", "1", CVAR_ARCHIVE_ND,
			"shadow edge filter radius, in shadow map texels; 0 for a hard edge",
			0, 8, qfalse },

		// How far along its own normal a point moves before it asks the map about
		// itself, in world units, scaled by how edge-on the light is.
		//
		// This is the cure for self-shadowing that does NOT detach shadows from
		// their casters; see the note in light_vert.tmpl for why a bigger depth bias
		// is the wrong lever for the same job.
		{ &r_shadowMapNormalOffset, "r_shadowMapNormalOffset", "4", CVAR_ARCHIVE_ND,
			"how far along the normal a shadow lookup moves, in world units",
			0, 64, qfalse },

		// THE SUN'S OWN BLOCK OF THE ATLAS, and it is LATCHED because it is a
		// size.
		//
		// A block is six tiles - 24 MB at a tile of 1024 - and the image is
		// made once, at init. A cvar that could add a block afterwards would
		// describe a grid that is not there, and every piece of tile
		// arithmetic would go on being correct about the wrong picture, which
		// is the failure mode that produces a shadow in a place nothing is
		// standing.
		//
		// On by default, like the rest of the sun: r_sunLightWorld lights the
		// inside of a building through its roof until this exists, so shipping
		// the light on and the shadow off would be shipping the half that
		// looks wrong.
		{ &r_sunShadow, "r_sunShadow", "1", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"give the map's sun a block of the shadow atlas", 0, 1, qtrue },

		// HOW MANY SLICES, and why fewer is a real setting rather than a
		// downgrade: each one is a walk of the world and a pass over its
		// casters, so this is the sun's whole cost in one number.
		{ &r_sunShadowCascades, "r_sunShadowCascades", "4", CVAR_ARCHIVE_ND,
			"how many slices the sun cuts its view into",
			1, MAX_SUN_CASCADES, qtrue },

		// WHERE THE CUTS FALL. 0 spaces them evenly and 1 spaces them by ratio;
		// see SunShadowSplits for why neither is usable alone. Both ends are
		// reachable because a bad picture has to be attributable: "the near
		// shadows are coarse" and "the far ones are missing" are the two
		// failures this dial sits between.
		{ &r_sunShadowLambda, "r_sunShadowLambda", "0.5", CVAR_ARCHIVE_ND,
			"where the sun's cascades cut: 0 even, 1 by ratio",
			0, 1, qfalse },

		// HOW FAR OUT THE CASCADES REACH, in world units, and NOT the camera's
		// far plane.
		//
		// zFar in these maps is tens of thousands of units - it is a clipping
		// distance, not a distance anything is at - and cascades stretched to
		// it would spend three of their four slices on empty air. This is the
		// distance past which a shadow is a few pixels across and nobody
		// misses it.
		{ &r_sunShadowRange, "r_sunShadowRange", "3000", CVAR_ARCHIVE_ND,
			"how far the sun's shadows reach, in world units",
			256, 32768, qfalse },

		// HOW FAR BEHIND THE VOLUME A CASTER STILL COUNTS.
		//
		// The volume is fitted to what the camera can see, and what casts into
		// it stands between it and the sun - outside it. Without this the near
		// plane sits on the front of the sphere and every such caster is
		// clipped away, which does not look like a missing caster: it looks
		// like the shadows simply stop at a line across the floor.
		{ &r_sunShadowPad, "r_sunShadowPad", "1024", CVAR_ARCHIVE_ND,
			"how far behind the sun's volume a caster still reaches it, in world units",
			0, 16384, qfalse },

		// The map drawn into the corner of the frame, as grey. Not a leftover: a
		// depth attachment is invisible to every screenshot this project takes, so
		// without this the four steps that follow would each be built on a claim
		// that nothing can check.
		// WHICH light's cube, and not merely whether to draw one: the atlas
		// holds several now, so 1 is the first slot, 2 the second, and a value
		// past the number of slots draws nothing rather than a neighbour's
		// tiles. The box on screen stays the shape of ONE light's grid - three
		// tiles across and two down - because that is the thing being read.
		{ &r_shadowMapDebug, "r_shadowMapDebug", "0", CVAR_CHEAT,
			"draw one block of the shadow atlas in the corner of the screen; 1 "
			"is the first light, and the block after the last light is the sun",
			0, MAX_SHADOW_LIGHTS + 1, qtrue },

		// A dynamic light that follows the camera.
		//
		// Retail maps get their dynamic lights from the game - a saber, a blaster
		// bolt, an explosion - and the headless bench has none of those, so the
		// per-pixel light path and everything built on it ran in exactly zero
		// automated runs. This is the light that makes them measurable, and it is
		// useful by hand for the same reason: it puts a light wherever you can look.
		{ &r_headlight, "r_headlight", "0", CVAR_CHEAT, "add a dynamic light at the camera", 0, 1, qtrue },
		{ &r_headlightRadius, "r_headlightRadius", "512", CVAR_CHEAT,
			"radius of the camera light in world units",
			16, 8192, qfalse },

		// Where the light sits relative to the eye, in the camera's own axes:
		// forward, left, up. A string because it is three numbers that only mean
		// anything together, and three cvars would let two of them be set and the
		// third forgotten.
		//
		// A light AT the eye is the one arrangement in which shadows are invisible
		// by construction: what a light cannot see is exactly what the camera
		// cannot see, so every lit pixel is unshadowed and a broken shadow term
		// looks identical to a working one. The default is a step forward, which is
		// enough to keep the near plane out of the wall behind you; a lane that
		// wants to photograph a shadow moves it.
		{ &r_headlightOffset, "r_headlightOffset", "16 0 0", CVAR_CHEAT,
			"where the camera light sits: forward, left, up" },

		// HOW BRIGHT IT IS, and it is a separate number from the radius because
		// of a defect rather than a preference.
		//
		// A dynamic light's contribution is scaled by its own radius over
		// twenty-five before it reaches the shader, so a lamp reaching a
		// thousand units arrives forty-one times brighter than its colour says.
		// Everything it touches pins at white, and a shadow on a white surface
		// has no EDGE: a filter that lets a ninth of the light through still
		// saturates, so every filter width draws the same picture. Measured on
		// the bench's fixture at full colour - the shadow edge holds no
		// intermediate value at all, in any of the three widths.
		//
		// So a lane that measures a filtered edge has to turn the lamp down,
		// and until r_dlightMethod's intensity curve is fixed (PBR-23) there is
		// no other way to do it: the radius cannot be lowered without moving
		// the light out of range of the floor entirely.
		{ &r_headlightColor, "r_headlightColor", "1 1 1", CVAR_CHEAT,
			"the camera light's colour: red, green, blue" },

		// Decided per draw rather than at shader load, deliberately: that is what
		// lets one run draw the same room both ways and subtract the two frames.
		// r_liquids is the precedent and the reason is the same.
		{ &r_fakeLightVolumes, "r_fakeLightVolumes", "1", CVAR_ARCHIVE_ND,
			"draw the hand-built light beams retail maps carry as geometry" },
		{ &r_uploadQueue, "r_uploadQueue", "1", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"upload textures through a second command buffer instead of blocking the frame" },
		// The rest of the Quake 3 family spells this "r_ext_compressed_textures".
		// Ours was one letter short, so a config written for any other engine of the
		// family did nothing here and said nothing about it - and check_cvars.py
		// cannot catch it, because it looks for two SPELLINGS of one name and these
		// are two different names. Old spelling still read once at startup, the same
		// way g_saberMoreRealistic was handled in section 6.
		{ &r_ext_compressed_textures, "r_ext_compressed_textures", "0", CVAR_ARCHIVE_ND, "1 uploads textures as BC3 where the device supports it" },
		{ &r_ext_multitexture, "r_ext_multitexture", "1", CVAR_ARCHIVE_ND, "an OpenGL extension switch; the one place that read it is commented out" },
		{ &r_ext_texture_env_add, "r_ext_texture_env_add", "1", CVAR_ARCHIVE_ND|CVAR_LATCH, "0 stops materials collapsing an added stage into one pass" },
		// THE SWITCH, and not an amount whatever its default looks like. The
		// amount is r_ext_max_anisotropy; this is read as a boolean everywhere
		// it is read, and its default of 16 is an old copy of the other one.
		//
		// Not latched: what it decides is a field in VkSamplerCreateInfo, and
		// RE_BeginFrame answers it by rebuilding a cache of at most thirty-two
		// samplers. See the SAMPLERS rung there.
		{ &r_ext_texture_filter_anisotropic, "r_ext_texture_filter_anisotropic", "16", CVAR_ARCHIVE_ND,
			"0 turns anisotropic filtering off, non-zero turns it on" },
		// NOT latched. vk_set_dynamic_glow re-reads it and RE_BeginFrame rebuilds
		// the attachments, the render passes and the pipelines against the answer -
		// the TARGETS rung, the same one multisampling uses. The device survives,
		// the textures survive, and the level is not reloaded.
		{ &r_DynamicGlow, "r_DynamicGlow", "0", CVAR_ARCHIVE_ND, "Enable dynamic glow effect" },
		{ &r_DynamicGlowAllStages, "r_DynamicGlowAllStages", "0", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"In Vanilla certain glow stages are skipped, render those anyway" },
		{ &r_DynamicGlowIntensity, "r_DynamicGlowIntensity", "1.13f", CVAR_ARCHIVE_ND, "glow blend strength: value minus 1, clamped 0.01 to 4, becomes bloom intensity" },
		// The TEXTURES rung. None of these is latched any more: RE_BeginFrame
		// notices them and calls R_ReloadImages, which reads every file-backed
		// texture from disk again and uploads it with the settings in force now.
		// They are all UPLOAD-time settings - picmip shifts the dimensions,
		// texturebits and compression choose the internal format, intensity is
		// baked into the pixels - which is why they needed a restart at all.
		{ &r_picmip, "r_picmip", "0", CVAR_ARCHIVE, "mip levels dropped at load; each one halves both sides of every texture", 0, 16, qtrue },
		{ &r_smartpicmip, "r_smartpicmip", "1", CVAR_ARCHIVE_ND, "Applies r_picmip setting to map textures only." },
		// THE DEFERRED PIXEL PIPELINE - LOAD-01. Off puts every picture back on
		// the path where the decode happens before the image_t exists, which is
		// what every comparison against an older tree needs. Not latched: the
		// queue is drained every frame, so there is never a moment where turning
		// it off leaves something half made.
		{ &r_imagePipe, "r_imagePipe", "1", CVAR_ARCHIVE_ND, "hand a picture out before its pixels are decoded" },
		// HOW MANY THREADS DECODE PICTURES. -1 is one per hardware thread less
		// the one that dispatches, which is a worker too whenever it waits. 0
		// runs every decode on the calling thread and is what the pipeline did
		// before it had a pool - the honest way to measure what the threads are
		// worth. Read once, at R_Init, so vid_restart is what applies a change.
		{ &r_imageThreads, "r_imageThreads", "-1", CVAR_ARCHIVE_ND | CVAR_LATCH, "threads that decode pictures: -1 for one per core, 0 for none" },
		// BUILD A PIPELINE WHEN SOMETHING FIRST DRAWS WITH IT - SHD-14. Off
		// builds it when the material is finished, which is what the renderer
		// always did and what every comparison needs. Not latched: a pipeline
		// that already exists is not rebuilt either way, so the switch only
		// decides what happens to the next one.
		{ &r_lazyPipelines, "r_lazyPipelines", "1", CVAR_ARCHIVE_ND, "build a Vulkan pipeline on the first draw that needs it" },
		{ &r_colorMipLevels, "r_colorMipLevels", "0", CVAR_NONE, "tints each generated mip level to show which one a surface is using" },
		{ &r_detailTextures, "r_detailtextures", "1", CVAR_ARCHIVE_ND|CVAR_LATCH, "0 drops stages marked detail when a material finishes parsing" },
		{ &r_texturebits, "r_texturebits", "0", CVAR_ARCHIVE_ND, "texture depth at upload: 16 or less packs to 16-bit, anything else is 32" },
		{ &r_overBrightBits, "r_overBrightBits", "0", CVAR_ARCHIVE_ND|CVAR_LATCH, "overbright shift in bits, 0 to 2" },
		// Two, which is what the maps were lit for.
		//
		// This scales the lightmap as it is read - R_ColorShiftLightingBytes
		// shifts by ( r_mapOverBrightBits - tr.overbrightBits ) - and the shader
		// then multiplies by ( 1 << tr.overbrightBits ). The two exponents cancel:
		// what reaches the screen is 2^r_mapOverBrightBits, whatever
		// r_overBrightBits is set to. Retail ran 1 and 2, which is four; this tree
		// ran 0 and 0, which is one, and that is why the maps were dark.
		//
		// Being an exponent on the LIGHTMAP is also why it does not touch
		// characters: a model is not lightmapped, it is lit from the light grid.
		// Tried on hardware in Outcast before being set here, and the report was
		// the map much better lit with no NPC looking wrong - which is exactly
		// what the arithmetic predicts and is worth more than the arithmetic.
		{ &r_mapOverBrightBits, "r_mapOverBrightBits", "2", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"how much brighter the map is drawn than its lightmap says" },
		{ &r_simpleMipMaps, "r_simpleMipMaps", "1", CVAR_ARCHIVE_ND, "1 builds mip levels with a 2x2 box filter, 0 with a wider one" },
		{ &r_vertexLight, "r_vertexLight", "0", CVAR_ARCHIVE|CVAR_LATCH, "1 lights the world from vertex colours instead of lightmaps, and drops dlights" },
		{ &r_uiFullScreen, "r_uifullscreen", "0", CVAR_NONE, "1 keeps a material's lightmap stages even with r_vertexLight on" },
		{ &r_subdivisions, "r_subdivisions", "4", CVAR_ARCHIVE_ND, "how flat a curved surface may be before it is subdivided, in world units", 0, 80, qfalse },

		{ &r_fullbright, "r_fullbright", "0", CVAR_ARCHIVE_ND, "lightmaps white and the light grid full, so everything is evenly lit" },
		{ &r_intensity, "r_intensity", "1", CVAR_NONE, "multiplier baked into every texel at upload, never below 1" },
		{ &r_singleShader, "r_singleShader", "0", CVAR_CHEAT|CVAR_LATCH, "draw the whole world with one material, so a frame shows geometry rather than art; needs a map reload" },
		{ &r_lodCurveError, "r_lodCurveError", "250", CVAR_ARCHIVE_ND, "how much error a curved surface may have before it is subdivided further" },
		{ &r_lodbias, "r_lodbias", "0", CVAR_ARCHIVE_ND, "added to the model detail level chosen; higher means coarser models" },

		{ &r_flares, "r_flares", "1", CVAR_ARCHIVE_ND, "0 turns light flares off" },
		//r_flareSize							= Cvar_Get( "r_flareSize",						"40",						CVAR_ARCHIVE_ND, "" );
		//r_flareFade							= Cvar_Get( "r_flareFade",						"10",						CVAR_ARCHIVE_ND, "" );
		//r_flareCoeff						= Cvar_Get( "r_flareCoeff",						"150",						CVAR_ARCHIVE_ND, "" );
		//Cvar_CheckRange(r_flareCoeff, 0.1f, 250, qfalse);

		{ &r_znear, "r_znear", "4", CVAR_ARCHIVE_ND, "near clip plane in world units", 0.001f, 10, qfalse },
		{ &r_zproj, "r_zproj", "64", CVAR_ARCHIVE_ND, "distance from the eye to the projection plane in world units" },
		{ &r_fastsky, "r_fastsky", "0", CVAR_ARCHIVE_ND, "0 draws the sky; 1 and up skip it and clear to a colour, and 1 also kills portals" },
		{ &r_inGameVideo, "r_inGameVideo", "1", CVAR_ARCHIVE_ND, "play the videos that maps put on screens in the world; read here only by the old menu" },
		{ &r_drawSun, "r_drawSun", "0", CVAR_ARCHIVE_ND, "0 skips the sun in the sky pass, non-zero draws it" },
		{ &r_dynamiclight, "r_dynamiclight", "1", CVAR_ARCHIVE, "0 removes every dynamic light from the scene before it is drawn" },
		{ &r_finish, "r_finish", "0", CVAR_ARCHIVE_ND, "1 waits for the graphics queue to go idle at the start of every view" },
		{ &r_textureMode, "r_textureMode", "GL_LINEAR_MIPMAP_LINEAR", CVAR_ARCHIVE, "texture filter, by its OpenGL name, from GL_NEAREST to GL_LINEAR_MIPMAP_LINEAR" },
		{ &r_swapIntervalRenderer, "r_swapInterval", "0", CVAR_ARCHIVE_ND,
			"vertical sync: 0 off, 1 on, 2 adaptive, 3 mailbox" },
		// Registering a cvar marks it modified, and the first frame would otherwise
		// rebuild a swapchain that was built moments ago with this very value.
		// Measured: "rebuilding the swapchain only" in every log, once, at startup.

		{ &r_modeRenderer, "r_mode", "-2", CVAR_ARCHIVE, "window size: -2 the desktop, -1 r_customwidth by r_customheight, 0 and up a mode" },
		{ &r_customwidthRenderer, "r_customwidth", "1600", CVAR_ARCHIVE, "window width in pixels, used when r_mode is -1" },
		{ &r_customheightRenderer, "r_customheight", "1024", CVAR_ARCHIVE, "window height in pixels, used when r_mode is -1" },
		{ &r_markcount, "r_markcount", "100", CVAR_ARCHIVE_ND, "how many decals of one kind are kept, up to 500; 0 or less turns marks off" },
		{ &r_gamma, "r_gamma", "1", CVAR_ARCHIVE_ND, "display gamma, 0.5 to 3" },
		{ &r_facePlaneCull, "r_facePlaneCull", "1", CVAR_ARCHIVE_ND, "0 stops world faces being culled by their own plane" },
		{ &r_cullRoofFaces, "r_cullRoofFaces", "0", CVAR_CHEAT, "cull upward-facing surfaces, which is what an automap shot wants and nothing else does" },	//attempted smart method of culling out upwards facing surfaces on roofs for automap shots -rww
		{ &r_roofCullCeilDist, "r_roofCullCeilDist", "256", CVAR_CHEAT, "how close to the ceiling a surface has to be for r_cullRoofFaces to drop it" },	//attempted smart method of culling out upwards facing surfaces on roofs for automap shots -rww
		{ &r_ambientScale, "r_ambientScale", "0.6", CVAR_NONE, "scales entity ambient light from the light grid; -1 forces fullbright instead" },
		{ &r_directedScale, "r_directedScale", "1", CVAR_NONE, "scales the directed light on entities; 1 leaves the grid's own value" },

		// THE ADD THAT EVERY MODEL GETS, ALWAYS - now a number instead of a
		// constant, and the default is the constant so nothing moves.
		//
		// R_SetupEntityLighting has carried "bonus items and view weapons have a
		// fixed minimum add" since id Tech 3, under a condition that reads
		// if (1 /* ent->e.renderfx & RF_MORELIGHT */) - the flag commented out of
		// its own test. So the comment says two kinds of entity and the code means
		// all of them, everywhere, and 32 of 255 is twelve and a half percent of
		// full light added to the ambient of every model in the frame including
		// ones standing in the dark.
		//
		// It is invisible to everything else in the lighting system: r_ambientScale
		// multiplies what came out of the grid and this is added afterwards, and
		// the tone curve only ever sees the sum. Measured 29 August on all 106
		// retail BSPs: the grid's ambient sits on 255 in 1.57% of samples and is
		// low nearly everywhere, so this add is a large share of what lights a
		// character at all - which is why it is a cvar and not a deletion.
		//
		// THE DEFAULT IS ZERO, which is a change to the picture and is meant to
		// be. The rule this project works to is that a cvar which changes the
		// look ships with the NEW behaviour on: a switch nobody remembers to
		// turn on has not been evaluated, it has been shelved. So the default is
		// the code doing what its own comment says - a minimum add for bonus
		// items and view weapons, and nothing for everybody else - and
		// r_entityMinLight 32 puts id Tech 3's constant back in one line.
		//
		// What that looks like: a character standing where the light grid has
		// nothing to give is now a silhouette instead of being lit to an eighth
		// of full. That is the honest picture of what the map says, and whether
		// it is the picture we want is a question for eyes, not for a measurement.
		{ &r_entityMinLight, "r_entityMinLight", "0", CVAR_ARCHIVE_ND,
			"light added to every model's ambient whatever the map says, 0..255; 32 is id Tech 3's constant" },

		// THE SUN, REACHING A MODEL - PBR-37, first piece.
		//
		// tr.sunLight had no readers in the whole tree: a map's q3map_sun line
		// was parsed, normalised, scaled by its intensity token and then dropped.
		// This is the multiplier on giving it back, to ENTITIES only - the world
		// already has the sun baked into its lightmap and adding it there counts
		// it twice.
		//
		// On by default, because a switch nobody remembers to turn on has not
		// been evaluated. 0 is what this renderer did until today.
		{ &r_sunLight, "r_sunLight", "1", CVAR_ARCHIVE_ND,
			"how much of the map's own sun reaches models; 0 is the old behaviour, where it reached nothing" },

		// THE SAME SUN, ON THE WORLD - PBR-37, second piece.
		//
		// Separate from r_sunLight above because the two are not the same
		// question. A model is not lightmapped, so giving it the sun restores a
		// term the bake destroyed and nothing else. A world surface HAS the sun
		// in its lightmap already, clipped, and adding it again counts it twice
		// - once at whatever q3map2 managed to fit and once at full range.
		//
		// It is on by default anyway, and the reason is the rule rather than an
		// argument that double counting is correct: a switch nobody remembers
		// to turn on has not been evaluated. What it buys, and what the eye has
		// to judge, is that outdoor light becomes a live quantity with a
		// direction instead of a byte fixed at bake time - which is the thing
		// shadows and glare both need and neither can have while the sun is
		// only in the lightmap. Set it to 0 for the old picture.
		//
		// The number is a multiplier, so a map whose q3map_sun intensity was
		// chosen for a bake can be brought down without touching the map.
		{ &r_sunLightWorld, "r_sunLightWorld", "1", CVAR_ARCHIVE_ND,
			"how much of the map's own sun is added to world surfaces at runtime; the lightmap already holds a clipped copy of it" },
		{ &r_autoMap, "r_autoMap", "0", CVAR_ARCHIVE_ND, "draw the automap, which is multiplayer's and here for debugging" },	//automap renderside toggle for debugging -rww
		{ &r_autoMapDisable, "r_autoMapDisable", "1", CVAR_NONE, "switch the automap off whatever else asks for it" },
		{ &r_showImages, "r_showImages", "0", CVAR_CHEAT, "fill the screen with every texture currently loaded" },
		// LOAD-07. On by default because the measurement says so - the second
		// map of a mission spent 3026 ms decoding pictures the first one had
		// already decoded. Off is the old behaviour, kept as the way to tell
		// whether a texture defect belongs to this or to something else.
		{ &r_keepImages, "r_keepImages", "1", CVAR_ARCHIVE_ND, "keep pictures that came from a file across a map change" },
		// The ceiling on that. 512 MB is about five maps' worth of the art this
		// engine ships with and one or two of a high-resolution override pack,
		// which is the case it exists for - a cache with no bound is a leak.
		{ &r_keepImagesMB, "r_keepImagesMB", "512", CVAR_ARCHIVE_ND, "how much video memory kept pictures may use, in megabytes" },
		{ &r_debugLight, "r_debuglight", "0", CVAR_TEMP, "prints the ambient and directed light worked out for each lit entity" },
		{ &r_debugView, "r_debugView", "0", CVAR_TEMP,
			"show one term of the lighting instead of the frame; \"debugview\" lists them" },
		{ &r_skyCubemap, "r_skyCubemap", "1", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"gather the six sky faces into one cubemap; 0 keeps the six-quad box" },
		{ &r_debugSort, "r_debugSort", "0", CVAR_CHEAT, "draw only surfaces at or below this sort key, which is how a sorting question gets an answer" },
		// NOT LATCHED, AND IT NEVER NEEDED TO BE. Every read of this cvar is
		// in a frame: R_AddWorldSurface asks it per surface per frame, the
		// backend asks it before it draws the sprites, and RE_BeginFrame
		// already empties the group list when it changes. The latch charged a
		// video restart for a value that is re-read fifty times a second.
		{ &r_surfaceSprites, "r_surfaceSprites", "1", CVAR_ARCHIVE_ND, "grass and foliage: 0 off, 1 on, 2 also merges the draw commands", 0, 2, qtrue },
		{ &r_surfaceWeather, "r_surfaceWeather", "0", CVAR_TEMP, "how dense the weather layer on surface sprites is; zero switches it off" },
		{ &r_windSpeed, "r_windSpeed", "0", CVAR_NONE, "how hard the wind pushes surface sprites" },
		{ &r_windAngle, "r_windAngle", "0", CVAR_NONE, "which way the wind blows surface sprites, in degrees" },
		{ &r_windGust, "r_windGust", "0", CVAR_NONE, "how much the wind's strength varies over time" },
		{ &r_windDampFactor, "r_windDampFactor", "0.1", CVAR_NONE, "how quickly the wind's push on surface sprites dies away" },
		{ &r_windPointForce, "r_windPointForce", "0", CVAR_NONE, "how hard the local gust at r_windPoint blows" },
		{ &r_windPointX, "r_windPointX", "0", CVAR_NONE, "the x coordinate of a point the wind blows away from, for a local gust" },
		{ &r_windPointY, "r_windPointY", "0", CVAR_NONE, "the y coordinate of the point the local gust blows away from" },
		{ &r_nocurves, "r_nocurves", "0", CVAR_CHEAT, "leave curved surfaces out of the world entirely, which is how you find out what a patch was hiding" },
		{ &r_drawworld, "r_drawworld", "1", CVAR_CHEAT, "draw the world surfaces, or leave everything but the entities out" },
		{ &r_drawfog, "r_drawfog", "2", CVAR_ARCHIVE_ND,
			"Fog mode\n"
		" 0 - disabled\n"
		" 1 - legacy fog\n"
		" 2 - fog collapse\n" },
		// Fog coloured by the map's own lighting instead of by one constant.
		//
		// Live rather than latched, and that is what makes it measurable: both
		// pipelines are built, the choice is made per draw, so two frames of one
		// scene can differ by this cvar alone. It changes the fog's COLOUR and never
		// its amount - see CalcVolumetricFog.
		{ &r_volumetricFog, "r_volumetricFog", "1", CVAR_ARCHIVE_ND,
			"Colour fog by the map's light grid instead of one flat colour" },
		{ &r_volumetricFogSamples, "r_volumetricFogSamples", "32", CVAR_ARCHIVE_ND,
			"Steps taken along the ray through a fog volume",
			4, 128, qtrue },
		{ &r_volumetricFogScale, "r_volumetricFogScale", "1.4", CVAR_ARCHIVE_ND,
			"Brightness of the light the fog picks up; 1 means a fully lit cell reproduces the old colour",
			0.1f, 8, qfalse },
		{ &r_lightmap, "r_lightmap", "0", CVAR_ARCHIVE_ND, "1 shows lightmaps alone, 2 also colour-codes them by brightness" },
		{ &r_distanceCull, "r_distanceCull", "0", CVAR_ARCHIVE_ND, "overrides the map's own far limit in world units; 0 keeps the map's" },
		{ &r_portalOnly, "r_portalOnly", "0", CVAR_CHEAT, "draw only what is seen through a portal, and nothing of the room you are standing in" },
		{ &r_skipBackEnd, "r_skipBackEnd", "0", CVAR_CHEAT, "build the frame and never submit it, which separates what the front end costs from what the back end does" },
		{ &r_lodscale, "r_lodscale", "5", CVAR_ARCHIVE_ND, "scales the size a model looks before its detail level drops, 0 to 20" },
		{ &r_norefresh, "r_norefresh", "0", CVAR_CHEAT, "run the frame without drawing it, which separates what the renderer costs from what everything else does" },
		{ &r_drawentities, "r_drawentities", "1", CVAR_CHEAT, "draw entities - models, effects, the player - or leave the world bare" },
		{ &r_nocull, "r_nocull", "0", CVAR_CHEAT, "skip frustum culling and draw everything, which is the control for every question about culling" },
		{ &r_novis, "r_novis", "0", CVAR_CHEAT, "ignore the map's visibility data and let culling do the work alone" },
		{ &r_showcluster, "r_showcluster", "0", CVAR_CHEAT, "print which PVS cluster the camera is in as it changes" },
		{ &r_speeds, "r_speeds", "0", CVAR_CHEAT, "print per-frame counts - surfaces, vertices, culling - instead of drawing quietly" },
		{ &r_verbose, "r_verbose", "0", CVAR_CHEAT, "print what the renderer is doing as it loads and draws" },
		{ &r_debugSurface, "r_debugSurface", "0", CVAR_CHEAT, "draw the collision hull of the surface under the crosshair" },
		{ &r_showtris, "r_showtris", "0", CVAR_NONE, "draw the wireframe over the scene" },
		{ &r_showsky, "r_showsky", "0", CVAR_CHEAT, "draw the sky in front of everything instead of behind it, which is how you see where it actually is" },
		// Which screen wipe to use, or -1 for the random pick the game makes. It
		// exists because a wipe chosen at random is a wipe nobody can take a picture
		// of twice, and the picture is the only way to see whether the boundary is
		// soft. See Dissolve_e in tr_dissolve.cpp for the order.
		//
		// Neither this nor the freeze below is cheat protected. They were, and the
		// bench could not set them: a cheat-protected cvar is forced back to its
		// default whenever cheats are off, silently, so the wipe ran normally and
		// the check photographed whatever it found. Neither of them can do anything
		// a player would call cheating - one picks which wipe, the other holds it
		// still.
		{ &r_dissolveType, "r_dissolveType", "-1", CVAR_ARCHIVE_ND, "-1 picks at random, else the wipe: 0-3 linear, 4 circular out, 6 circular in" },
		// Hold the wipe at a percentage instead of running it, so that a picture of
		// it is a picture of a known thing. -1 runs it normally.
		{ &r_dissolveFreeze, "r_dissolveFreeze", "-1", 0, "holds the screen wipe at a fixed percent 0 to 100; -1 lets it run" },
		{ &r_depthPrepass, "r_depthPrepass", "0", CVAR_ARCHIVE_ND,
			"fill the depth buffer with opaque geometry before shading it" },
		// Latched: it decides whether the depth attachment is copyable and how big
		// the copy is, and both are settled when the attachments are created.
		// NOT LATCHED ANY MORE. See the scene block in RE_BeginFrame: what it
		// decides is whether an attachment exists, which is the TARGETS rung
		// and not a reason to rebuild the device.
		{ &r_softParticles, "r_softParticles", "1", CVAR_ARCHIVE_ND,
			"fade transparent surfaces out where they meet solid geometry" },
		{ &r_softParticleScale, "r_softParticleScale", "32", CVAR_ARCHIVE_ND,
			"how many units ahead of solid geometry a transparent surface starts fading",
			0, 512, qfalse },
		// The other half of the same effect. A sprite the camera walks into is cut
		// off by the near clip plane, and the cut is a straight rectangle across the
		// screen - the same defect as the far one, at the other end.
		{ &r_softParticleNear, "r_softParticleNear", "24", CVAR_ARCHIVE_ND,
			"how many units in front of the camera a transparent surface has faded out completely",
			0, 512, qfalse },

		// Liquid surfaces. Not latched: which path a liquid face takes is decided
		// per draw, so both can be photographed inside one run - which is the only
		// way a lane can say the new one changed anything.
		//
		// One switch for water, slime and lava rather than one each, because they
		// are one rendering path with different material parameters. The parameters
		// below are the temporary shape of that: they belong in the .shader file so
		// that a mapper can author a swamp without an engine change, and they are
		// cvars today only because there is one liquid to tune and no keyword yet.
		// Effectively latched for one thing, and it is worth saying: whether
		// the scene is copied at the transparency break is decided when the
		// attachments are created, and a liquid needs that copy for its body,
		// its refraction and its shore foam. Turning this on in a session that
		// started without it gives water with a wave normal and nothing else.
		{ &r_liquids, "r_liquids", "1", CVAR_ARCHIVE_ND,
			"shade water, slime and lava surfaces as liquids" },
		{ &r_liquidWaveScale, "r_liquidWaveScale", "96", CVAR_ARCHIVE_ND,
			"how many world units across one wave is",
			1, 4096, qfalse },
		{ &r_liquidWaveSpeed, "r_liquidWaveSpeed", "1", CVAR_ARCHIVE_ND,
			"how fast the waves travel",
			0, 16, qfalse },
		{ &r_liquidNormalScale, "r_liquidNormalScale", "1", CVAR_ARCHIVE_ND,
			"how steep the procedural surface normal is",
			0, 8, qfalse },
		{ &r_liquidFresnel, "r_liquidFresnel", "1", CVAR_ARCHIVE_ND,
			"how much of the surface turns to reflection at a grazing angle",
			0, 1, qfalse },
		{ &r_liquidClarity, "r_liquidClarity", "192", CVAR_ARCHIVE_ND,
			"how far light gets through a liquid body, in world units",
			1, 8192, qfalse },
		{ &r_liquidFoam, "r_liquidFoam", "24", CVAR_ARCHIVE_ND,
			"how wide the band of foam at the shore is, in world units",
			0, 512, qfalse },
		{ &r_liquidRefract, "r_liquidRefract", "24", CVAR_ARCHIVE_ND,
			"how far a liquid surface bends what is seen through it",
			0, 256, qfalse },
		// How much of the map's own sky a liquid reflects, against the flat
		// colour that stood in for it. Not one: a reflection in water is dimmer
		// than what it reflects, because the surface transmits most of what
		// arrives and returns the rest, and a mirror-bright sky in a river reads
		// as a sheet of chrome. This is that loss, and it is a cvar because the
		// right amount of it is the kind of thing that is settled by looking.
		{ &r_liquidSkyReflect, "r_liquidSkyReflect", "0.7", CVAR_ARCHIVE_ND,
			"how much of the map's sky a liquid surface reflects",
			0, 1, qfalse },
		// How much the water blurs what is behind it, at full murk.
		//
		// Its own knob and not a fraction of the bend: they are different
		// physics wearing the same units. The bend is refraction at the surface
		// and is sharp; this is the medium in between, and it is the difference
		// between water and a sheet of glass with a highlight on it.
		{ &r_liquidBlur, "r_liquidBlur", "40", CVAR_ARCHIVE_ND,
			"how far a liquid blurs what is seen through it, at full murk",
			0, 256, qfalse },
		// Over how many units of thickness the surface fades in at the shore.
		//
		// A river does not end, it runs out, and what ends it here is the depth
		// test drawing a line. This is the soft-particle fade applied to a
		// liquid - same idea, same resolved depth, and the number it needs is
		// the thickness the body is already measured with.
		{ &r_liquidEdge, "r_liquidEdge", "12", CVAR_ARCHIVE_ND,
			"over how many world units a liquid fades in where it meets the shore",
			0, 256, qfalse },
		// The scene reflected in the surface, over the sky that stands behind it.
		// One number and not a step count: how far the march reaches is a
		// property of the technique and is written down in the shader beside the
		// walk, while how much of what it finds belongs on the water is a
		// property of the water.
		{ &r_liquidSsr, "r_liquidSsr", "1", CVAR_ARCHIVE_ND,
			"how much of the scene a liquid surface reflects back",
			0, 1, qfalse },
		// Modest on purpose. The web appears wherever the light nominally reaches,
		// and there are no shadows yet - so under a rock as happily as beside it.
		{ &r_liquidCaustic, "r_liquidCaustic", "0.5", CVAR_ARCHIVE_ND,
			"how much of the caustic web is applied under a liquid surface",
			0, 1, qfalse },
		// The seams on a character, and the reason they are there. A vertex is
		// duplicated wherever the texture mapping is cut and again wherever the body
		// is cut into surfaces, and the exporter gave each copy its own normal, so
		// the lighting steps across the join. Measured on the retail kyle: 859 of
		// his 1725 distinct positions in LOD 0 carry more than one vertex.
		//
		// Latched, because it is applied once when a model is read.
		{ &r_weldModelNormals, "r_weldModelNormals", "1", CVAR_ARCHIVE|CVAR_LATCH,
			"share one normal between coincident vertexes of a character model" },
		// How far apart two normals may be and still be averaged.
		//
		// The angles in a real model run the whole way to a hundred and eighty
		// degrees, and the wide ones look like deliberate edges - fingers, a belt,
		// the rim of a nostril, the caps that close a limb off. Sixty was chosen to
		// leave all of those alone and it left too much: measured on the retail
		// kyle, the join between his torso and his shoulder has thirteen coincident
		// vertices whose normals are up to a hundred and ten degrees apart, which is
		// not a fold in a jumper - it is what the exporter wrote. Those are the ones
		// a person sees.
		//
		// A hundred and twenty was tried on hardware before it was set here, and the
		// report was that the shoulder improved with nothing visibly worse. It is
		// still short of a hundred and eighty, where a normal would be averaged with
		// its own opposite.
		{ &r_weldModelNormalsAngle, "r_weldModelNormalsAngle", "120", CVAR_ARCHIVE|CVAR_LATCH,
			"the widest angle between two coincident normals that is still a smooth join" },
		{ &r_shownormals, "r_shownormals", "0", CVAR_CHEAT, "draw a short line out of every vertex along its normal" },
		{ &r_clear, "r_clear", "0", CVAR_CHEAT, "clear the colour buffer to a visible colour each frame, so anything the world failed to cover shows up" },
		{ &r_offsetFactor, "r_offsetFactor", "-1", CVAR_CHEAT, "the slope factor of the polygon offset decals are pushed forward by" },
		{ &r_offsetUnits, "r_offsetUnits", "-2", CVAR_CHEAT, "the constant part of the polygon offset decals are pushed forward by" },
		{ &r_lockpvs, "r_lockpvs", "0", CVAR_CHEAT, "stop updating which leaves are visible, so you can walk out of the set and see what the culling kept" },
		{ &r_debugStyle, "r_debugStyle", "-1", CVAR_CHEAT,
			"light one lightmap style white and every other one black, to see what it covers" },
		{ &r_printShaders, "r_printShaders", "0", CVAR_NONE,
			"print the name of every explicitly defined material as it is found" },
		{ &r_noportals, "r_noportals", "0", CVAR_NONE, "stop drawing through portals and mirrors, leaving them flat" },
		// 0 or 1. Two and three named the stencil volume and the flattened
		// projection, and both are gone; see tr_shadows.cpp, which is now a note
		// about what used to be in it. Clamped rather than left open, because a cvar
		// whose old values are still accepted and now do nothing is a cvar people
		// will keep setting.
		//
		// KEPT WHEN THIRTY-TWO OTHERS WENT, and the reason is the clamp rather
		// than the value. Its own description says the renderer reads nothing
		// here - only a commented-out line in tr_backend.cpp names it - so it
		// looks exactly like the rest of that sweep. It is not: cg_shadows is
		// registered again by the client and READ by the gamecode, and this
		// entry is what bounds it to nought or one. Deleting it would not remove
		// the cvar, it would remove the bound, and cg_shadows 2 would go back to
		// being a setting that is accepted and does nothing. That is the exact
		// failure the comment above was written about.
		{ &r_shadows, "cg_shadows", "1", CVAR_NONE,
			"the blob shadow under characters; the renderer reads nothing here - the shadow map is what casts now - and this entry stands to bound the value the gamecode reads",
			0, 1, qtrue },
		{ &r_marksOnTriangleMeshes, "r_marksOnTriangleMeshes", "0", CVAR_ARCHIVE_ND, "1 also puts decals on triangle mesh surfaces" },
		{ &cl_ratioFix, "cl_ratioFix", "1", CVAR_ARCHIVE, "" },
		{ &r_patchStitching, "r_patchStitching", "1", CVAR_ARCHIVE,
			"Enable stitching of neighbouring patch surfaces" },
		{ &r_maxpolys, "r_maxpolys", XSTRING( DEFAULT_MAX_POLYS ), CVAR_NONE, "" },
		{ &r_maxpolyverts, "r_maxpolyverts", XSTRING( DEFAULT_MAX_POLYVERTS ), CVAR_NONE, "" },

		// Vulkan
		{ &r_defaultImage, "r_defaultImage", "", CVAR_ARCHIVE_ND | CVAR_LATCH, "what a missing texture looks like: #rgb, #rrggbb, or the name of a file" },
		{ &r_device, "r_device", "-1", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"Select physical device to render:\n" \
		" 0+ - use explicit device index\n" \
		" -1 - first discrete GPU\n" \
		" -2 - first integrated GPU",
			-2, 8, qtrue },

		//r_stencilbits						= Cvar_Get("r_stencilbits",						"8",						CVAR_ARCHIVE_ND | CVAR_LATCH, "");
		// Four samples, not none.
		//
		// The log on a machine with a 3070 said "MSAA max: 15x, using 1x", and
		// that is not a choice anybody made - it is the retail default from an
		// era when multisampling cost something. This game is twenty-three years
		// old and the geometry it draws has hard silhouette edges everywhere: a
		// shoulder against a dark cockpit, a railing against a skybox. Tried on
		// hardware before changing it, and the report was better with nothing
		// visibly worse.
		//
		// Still latched and still archived, so a machine that cannot afford it
		// says so once and keeps the answer.
		// Not latched. Changing it rebuilds the attachments, the render passes and
		// the pipelines - which is what vk_restart_swapchain already does - rather
		// than the device, the textures, the interface and the level. See the
		// ladder in RE_BeginFrame.
		{ &r_ext_multisample, "r_ext_multisample", "4", CVAR_ARCHIVE_ND,
			"how many samples per pixel at the edges of geometry",
			0, 64, qtrue },
		{ &r_ext_supersample, "r_ext_supersample", "0", CVAR_ARCHIVE_ND, "1 renders at twice the width and height and downsamples on the blit", 0, 1, qtrue },
		{ &r_ext_alpha_to_coverage, "r_ext_alpha_to_coverage", "0", CVAR_ARCHIVE_ND, "alpha to coverage on alpha-tested surfaces, when multisampling is on", 0, 1, qtrue },
		{ &r_hdr, "r_hdr", "2", CVAR_ARCHIVE | CVAR_LATCH,
			"colour buffer: -1 four bits, 0 the window's own, 1 sixteen-bit normalised, 2 sixteen-bit float",
			-1, 2, qtrue },
		{ &r_mapGreyScale, "r_mapGreyScale", "0", CVAR_ARCHIVE_ND | CVAR_LATCH, "desaturates the map's own textures at load, 0 to 1", -1, 1, qfalse },
		// Sixteen, clamped to the device's own limit where it is lower. Two was the
		// default and two is what every player was getting: anisotropic filtering
		// is the difference between ground that keeps its texture towards the
		// horizon and ground that turns to mush, and on any card of this century
		// the cost of sixteen over two is not measurable next to what the engine is
		// already doing. The clamp lives in vk_image.cpp and always did.
		{ &r_ext_max_anisotropy, "r_ext_max_anisotropy", "16", CVAR_ARCHIVE_ND, "anisotropic samples per texel, 1 to 16, clamped to what the device allows", 1, 16, qtrue },
		{ &r_greyscale, "r_greyscale", "0", CVAR_ARCHIVE_ND, "desaturation of the finished frame, -1 to 1", -1, 1, qfalse },
		{ &r_dither, "r_dither", "0", CVAR_ARCHIVE_ND,
			"Set dithering mode:\n 0 - disabled\n 1 - ordered",
			0, 1, qtrue },
		{ &r_presentBits, "r_presentBits", "24", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"Select color bits used for presentation surfaces",
			16, 30, qtrue },
		// NOT LATCHED ANY MORE, the three of them. See the bloom block in
		// RE_BeginFrame: what switching bloom on needs is the attachments, the
		// render passes that name them and the pipelines built against those
		// passes - the same three dynamic glow needs, and the same rung. It
		// cost a video restart, which is the device destroyed and rebuilt,
		// every texture re-uploaded, the interface and the client game torn
		// down and the level reloaded, to turn on a blur.
		{ &r_bloom, "r_bloom", "0", CVAR_ARCHIVE_ND, "Enable bloom effect", 0, 1, qtrue },
		{ &r_bloom_threshold, "r_bloom_threshold", "0.05", CVAR_ARCHIVE_ND,
			"Color level to extract to bloom texture, default is 0.05",
			0.01f, 1, qfalse },
		{ &r_bloom_threshold_mode, "r_bloom_threshold_mode", "0", CVAR_ARCHIVE_ND,
			"Color extraction mode:\n 0: (r|g|b) >= threshold\n 1: (r + g + b ) / 3 >= threshold\n 2: luma(r, g, b) >= threshold" },
		{ &r_bloom_intensity, "r_bloom_intensity", "0.15", CVAR_ARCHIVE_ND,
			"Final bloom blend factor, default is 0.15",
			0.01f, 2, qfalse },
		{ &r_bloom_modulate, "r_bloom_modulate", "0", CVAR_ARCHIVE_ND,
			"Modulate extracted color:\n 0: off (color = color, i.e. no changes)\n 1: by itself (color = color * color)\n 2: by intensity (color = color * luma(color))" },
#ifdef HDR_DELUXE_LIGHTMAP
		{ &r_deluxeMapping, "r_deluxeMapping", "1", CVAR_ARCHIVE,
			"Reading deluxemaps when compiled with q3map2:\n 0: off (approximated from lightgrid)\n 1: on (compiled deluxemaps)" },
		{ &r_deluxeSpecular, "r_deluxeSpecular", "1", CVAR_ARCHIVE, "Scale the specular response from deluxemaps" },
#endif
#ifdef VK_DLIGHT_GPU
		{ &r_dlightMethod, "r_dlightMethod", "1", CVAR_ARCHIVE,
			"Dynamic light method:\n 0: CPU-based (fallback)\n 1: GPU-based (needs the PBR lighting path, which needs push descriptors) " },
#endif
#ifdef USE_PMLIGHT
		// One below two, not zero. Quake3e's zero selects the vq3 vertex-dlight path,
		// which is compiled behind USE_LEGACY_DLIGHTS and was never transplanted here -
		// there is no dlightBits anywhere in this renderer. So zero named a mode that
		// does not exist, and it behaved as one, silently: world surfaces went through
		// the per-pixel path either way, only models fell back to vertex lighting.
		// Clamping to one keeps that exact behaviour and stops advertising the third.
		{ &r_dlightMode, "r_dlightMode", "2", CVAR_ARCHIVE,
			"Dynamic lights:\n 1: per-pixel on world surfaces, vertex on models\n 2: per-pixel everywhere",
			1, 2, qtrue },
		{ &r_dlightScale, "r_dlightScale", "0.8", CVAR_ARCHIVE_ND, "scales dynamic light radius, 0.1 to 1 of what was asked for", 0.1f, 1, qfalse },
		{ &r_dlightIntensity, "r_dlightIntensity", "1.0", CVAR_ARCHIVE_ND, "scales dynamic light colour, 0.1 to 1", 0.1f, 1, qfalse },

		// HOW A DYNAMIC LIGHT FALLS OFF, and there are two answers because one
		// of them is what the art was made for and the other is what light
		// does.
		//
		// 0 is id Tech 3's: one minus the square of the distance over the
		// radius. Flat near the light, straight to nothing at the radius.
		// Every material in both retail games was authored by somebody looking
		// at it.
		//
		// 1 is the inverse square with a window that brings it to nought at the
		// radius. Nearer surfaces get brighter and further ones get much
		// darker, which is what a lamp actually does and what makes a corridor
		// read as lit by its lamps rather than by a wash.
		//
		// The two are normalised to agree at half the radius, so a light that
		// was tuned by eye stays roughly where it was at the distance it was
		// tuned at. See common/attenuation.glsl for the arithmetic and for why
		// the normalisation is written as a division rather than as a number.
		{ &r_dlightFalloff, "r_dlightFalloff", "1", CVAR_ARCHIVE_ND,
			"dynamic light falloff: 0 id Tech 3, 1 inverse square with a window",
			0, 1, qtrue },
#endif

		{ &r_dlightSaturation, "r_dlightSaturation", "1", CVAR_ARCHIVE_ND, "lerps dynamic light colour toward grey, 0 grey to 1 unchanged", 0, 1, qfalse },

		// CLUSTERED LIGHTING, and it is a switch rather than a setting because
		// there is nothing to tune: on and off have to draw the same picture.
		//
		// Every fragment on the summed path walks the whole light array and
		// early-outs on distance. Clustering does that walk once a frame on the
		// processor, per box of the frustum, and hands the fragment a word
		// saying which lights can possibly reach it - so the picture is
		// identical by construction and only the cost moves. If a pixel
		// changes, the grid on the card and the grid on the processor have
		// stopped agreeing, and that is a bug and not a quality setting.
		//
		// Defaults ON. It is not archived: the whole value of it being a cvar
		// is turning it off next to a frame that was drawn with it on, and an
		// archived cvar is one that survives into a session where nobody
		// remembers setting it.
		{ &r_clusteredLights, "r_clusteredLights", "1", CVAR_NONE,
			"cull dynamic lights per cluster instead of per pixel; must not change the picture",
			0, 1, qtrue },

		{ &r_roundImagesDown, "r_roundImagesDown", "1", CVAR_ARCHIVE_ND, "1 rounds a texture down to the lower power of two, 0 rounds it up" },
		{ &r_nomip, "r_nomip", "0", CVAR_ARCHIVE, "Apply picmip only on worldspawn textures", 0, 1, qtrue },

		// Registering a cvar marks it modified, and the TEXTURES rung in
		// RE_BeginFrame watches exactly these. Without this the first frame of every
		// launch reloads every texture in the game to apply the settings it was
		// just started with - which on the first run of the picmip lane happened
		// before the map even loaded, and reloaded the nine images that existed at
		// that point for nothing.
		{ &r_refraction, "r_refraction", "1", CVAR_ARCHIVE,
			"Screen-space refraction for distorting surfaces",
			0, 1, qtrue },
		{ &r_refractionScale, "r_refractionScale", "1", CVAR_ARCHIVE,
			"How far a refracting surface bends what is behind it",
			0, 4, qfalse },
		{ &r_refractionChromatic, "r_refractionChromatic", "0.04", CVAR_ARCHIVE,
			"How far apart the colour channels refract; 0 turns the split off",
			0, 0.5, qfalse },
#ifdef USE_VK_PBR
		{ &r_baseNormalX, "r_baseNormalX", "1.0", CVAR_ARCHIVE | CVAR_LATCH, "default X scale of tangent-space normals for stages with no normalScale" },
		{ &r_baseNormalY, "r_baseNormalY", "1.0", CVAR_ARCHIVE | CVAR_LATCH, "default Y scale of tangent-space normals for stages with no normalScale" },
		{ &r_baseParallax, "r_baseParallax", "0.05", CVAR_ARCHIVE | CVAR_LATCH, "default parallax height scale for stages that have a normal map" },
		{ &r_baseSpecular, "r_baseSpecular", "0.04", CVAR_ARCHIVE | CVAR_LATCH, "default specular reflectance for PBR stages, 0.04 being the dielectric value" },
#ifdef VK_CUBEMAP
		{ &r_cubeMapping, "r_cubeMapping", "0", CVAR_ARCHIVE | CVAR_LATCH, "image-based lighting from cubemaps, loaded from the map's entities" },
#endif
#ifdef VK_COMPUTE_NORMALMAP
		{ &r_genNormalMaps, "r_genNormalMaps", "0", CVAR_ARCHIVE | CVAR_LATCH,
			"Approximate normal maps from baked diffuse (albedo) textures" },
#endif
#endif


		// THE RENDER SIZE GROUP, and none of the four is latched any more.
		//
		// The latch never worked. What reads these sits inside
		// "if ( glConfig.vidWidth == 0 )" in vk_create_window - true exactly
		// once, when the window is made - and vid_restart keeps the window. So
		// the restart they charged for could not apply them and the only way to
		// change any of the four was to quit and start again. RE_BeginFrame
		// notices them now and rebuilds the targets: see the ladder there.
		//
		// The two sizes gained a range at the same time, for the reason
		// r_shadowMapSize did: while a value could only be set before the
		// renderer existed, a number that makes no image was unreachable. Now it
		// is typed at a console.
		{ &r_renderWidth, "r_renderWidth", "800", CVAR_ARCHIVE_ND, "render target width in pixels; only used when r_renderScale is on", 64, 8192, qtrue },
		{ &r_renderHeight, "r_renderHeight", "600", CVAR_ARCHIVE_ND, "render target height in pixels; only used when r_renderScale is on", 64, 8192, qtrue },
		{ &r_renderScale, "r_renderScale", "0", CVAR_ARCHIVE_ND,
			"Scaling mode to be used with custom render resolution:\n"
		" 0 - disabled\n"
		" 1 - nearest filtering, stretch to full size\n"
		" 2 - nearest filtering, preserve aspect ratio (black bars on sides)\n"
		" 3 - linear filtering, stretch to full size\n"
		" 4 - linear filtering, preserve aspect ratio (black bars on sides)\n",
			0, 4, qtrue },
		{ &r_ignorehwgamma, "r_ignorehwgamma", "0", CVAR_ARCHIVE_ND | CVAR_LATCH,
			"Overrides hardware gamma capabilities",
			0, 1, qtrue },


	/*
	Ghoul2 Insert Start
	*/
#ifdef _DEBUG
#endif
		{ &r_noServerGhoul2, "r_noserverghoul2", "0", CVAR_CHEAT, "keep the server from building its own Ghoul2 model instances" },
		{ &r_Ghoul2AnimSmooth, "r_ghoul2animsmooth", "0.3", CVAR_NONE, "how much character bone motion is smoothed; only above 0 and below 1 does anything" },
		// Ghoul2's own knobs, back from the single-player renderer this one
		// replaced. They arrived here commented out, along with the code they
		// guarded, because this renderer came by way of a multiplayer fork that had
		// dropped them - and one of them was not a debug switch at all.
		//
		// The name is spelt with the u it is missing everywhere else in this file;
		// the old one is registered too, so a config that has it keeps working.
		// How much bigger the head-up display is drawn than it was authored. Not
		// applied to menus: a menu is fitted to the window already, so there is
		// nothing for a magnifier to fix. Distance field text stays sharp at any
		// value of this, which is what makes it worth having at all - magnifying a
		// bitmap font was how it used to look.
		{ &r_uiScale, "r_uiScale", "1", CVAR_ARCHIVE, "Size of the head-up display, 0.5 to 2", 0.5f, 2.0f, qfalse },

		{ &r_Ghoul2UnSqashAfterSmooth, "r_ghoul2unsquashaftersmooth", "1", CVAR_NONE,
			"Remove non-uniform scale from bones after animation smoothing" },
		{ NULL, "r_ghoul2unsqashaftersmooth", "1", CVAR_NONE, "Old spelling of r_ghoul2unsquashaftersmooth" },

		{ &r_Ghoul2UnSqash, "r_ghoul2unsquash", "1", CVAR_NONE,
			"Remove non-uniform scale from bone matrices. Off is what this renderer did before it was asked" },
		{ &r_Ghoul2NoLerp, "r_ghoul2nolerp", "0", CVAR_NONE, "Never interpolate between animation frames" },
		{ &r_Ghoul2NoBlend, "r_ghoul2noblend", "0", CVAR_NONE, "Never blend between animations" },
		// The last of the five Ghoul2 knobs, and the one that lets section 3 ask
		// "is the jitter in the animation or in the clock feeding it" without a code
		// change. Default 2 is exactly what this renderer did before the cvar
		// existed, so nothing moves until somebody turns it.
		{ &r_Ghoul2TimeBase, "r_ghoul2timebase", "2", CVAR_NONE,
			"which clock drives Ghoul2 animation: 0 the time the caller passed in, "
											"1 the client clock only, 2 the client clock falling back to the server one" },
		{ &r_Ghoul2BlendMultiplier, "r_ghoul2blendmultiplier", "1", CVAR_NONE,
			"Scale every animation blend time. 0 disables blending" },
		{ &broadsword, "broadsword", "0", CVAR_ARCHIVE_ND, "the ragdoll system, off by default; everything else named broadsword only means something while this is on" },
		{ &broadsword_kickbones, "broadsword_kickbones", "1", CVAR_NONE, "let a shot push individual bones about when a ragdoll is hit" },
		{ &broadsword_kickorigin, "broadsword_kickorigin", "1", CVAR_NONE, "let a shot move a ragdoll's origin and not only its bones" },
		{ &broadsword_dontstopanim, "broadsword_dontstopanim", "0", CVAR_NONE, "keep the animation running while a ragdoll settles instead of freezing it" },
		{ &broadsword_waitforshot, "broadsword_waitforshot", "0", CVAR_NONE, "holds a corpse's ragdoll until it is shot; 2 only when the death animation hit nothing" },
		{ &broadsword_effcorr, "broadsword_effcorr", "1", CVAR_NONE, "correct a ragdoll's effector positions after each settle" },
		{ &broadsword_ragtobase, "broadsword_ragtobase", "2", CVAR_NONE, "pull a ragdoll back toward its animation's pose as it settles" },
		{ &broadsword_dircap, "broadsword_dircap", "64", CVAR_NONE, "how far a ragdoll bone may be turned in one step" },
	/*
	Ghoul2 Insert End
	*/
		{ &r_modelpoolmegs, "r_modelpoolmegs", "20", CVAR_ARCHIVE, "megabytes reserved for the model pool; zero at startup on a machine with little memory" },

		{ &r_screenshotJpegQuality, "r_screenshotJpegQuality", "100", CVAR_ARCHIVE_ND, "JPEG quality for screenshots, 10 to 100", 10, 100, qtrue },


		// Defined in tr_subs.cpp, read by rd-common's font loader. It had a
		// definition and no registration, so the first font registered dereferenced
		// a null pointer - which is what a cvar_t* that only exists to satisfy the
		// linker does.
		{ &com_buildScript, "com_buildScript", "0", CVAR_NONE,
			"1 touches every asset on load, 2 also registers foreign fonts" },
	};

	size_t i;

	for ( i = 0; i < ARRAY_LEN( cvars ); i++ ) {
		const cvarDef_t *c = &cvars[i];
		cvar_t *v = Cvar_Get( c->name, c->value, c->flags, c->description );

		if ( c->dst != NULL )
			*c->dst = v;

		if ( c->rangeMin != c->rangeMax )
			Cvar_CheckRange( v, c->rangeMin, c->rangeMax, c->rangeIntegral );
	}

	// Registering a cvar counts as changing it, and these are the ones something
	// watches for a change: the video mode group drives vid_restart, the texture
	// group drives a texture reload. Left set, every one of them would fire once
	// on the first frame of every run.
	r_DynamicGlow->modified = qfalse;
	r_swapIntervalRenderer->modified = qfalse;
	r_modeRenderer->modified = qfalse;
	r_customwidthRenderer->modified = qfalse;
	r_customheightRenderer->modified = qfalse;
	r_device->modified = qfalse;
	r_ext_multisample->modified = qfalse;
	r_ext_alpha_to_coverage->modified = qfalse;
	r_ext_texture_filter_anisotropic->modified = qfalse;
	r_ext_max_anisotropy->modified = qfalse;
	r_bloom->modified = qfalse;
	r_refraction->modified = qfalse;
	r_softParticles->modified = qfalse;
	r_liquids->modified = qfalse;
	r_shadowMapSize->modified = qfalse;
	r_shadowMapLights->modified = qfalse;
	r_ambientOcclusion->modified = qfalse;
	r_aoHalf->modified = qfalse;
	r_ext_supersample->modified = qfalse;
	r_renderScale->modified = qfalse;
	r_renderWidth->modified = qfalse;
	r_renderHeight->modified = qfalse;
	r_bloom_threshold->modified = qfalse;
	r_bloom_intensity->modified = qfalse;
	r_picmip->modified = qfalse;
	r_texturebits->modified = qfalse;
	r_ext_compressed_textures->modified = qfalse;
	r_intensity->modified = qfalse;
	r_smartpicmip->modified = qfalse;
	r_roundImagesDown->modified = qfalse;
	r_nomip->modified = qfalse;
	r_colorMipLevels->modified = qfalse;
	r_simpleMipMaps->modified = qfalse;
	r_surfaceSprites->modified = qfalse;

	// Old spellings, carried over when nobody has set the new one. Has to come
	// after the table, because it reads the value the registration above put in.
	R_AdoptLegacyCvar( "r_ext_compress_textures", r_ext_compressed_textures );
	R_AdoptLegacyCvar( "r_offsetfactor", r_offsetFactor );
	R_AdoptLegacyCvar( "r_offsetunits", r_offsetUnits );

	if ( R_LowPhysicalMemory() )
		Cvar_Set( "r_modelpoolmegs", "0" );

	for ( i = 0; i < numCommands; i++ )
		R_AddCommand( commands[i].cmd, commands[i].func, "" );
}

/*
===============
R_Init
===============
*/
extern void R_InitWorldEffects( void ); //tr_WorldEffects.cpp
void R_Init( void ) {
	int i;
	byte *ptr;

	vk_debug("----- R_Init -----\n" );
	CL_RefPrintf(PRINT_ALL, "----- R_Init -----\n");
	/*
	THE IMAGE POOL IS CARRIED ACROSS THIS MEMSET - LOAD-07.

	tr.images is three fields - a list, a count and a capacity - and the blocks
	they point at are TAG_IMAGE_T, which outlives the hunk. When a map change
	kept its pictures, wiping those three fields is what would lose them: the
	image_t blocks and their Vulkan handles would still exist, the hash table
	(a file static) would still point at them, and the new pool would start
	handing out index 0 again - the same double-issued descriptor slot the note
	further down describes.

	So it is saved and put back. The note below says any non-hunk state added to
	tr has to be carried by hand or it leaks once per map load; this is the first
	thing that is carried rather than leaked.
	*/
	const image_pool_t	keptImages = tr.images;
	const qboolean		carryImages = tr_imagesCarried;

	// clear all our internal state
	Com_Memset( &tr, 0, sizeof( tr ) );
	Com_Memset( &backEnd, 0, sizeof( backEnd ) );
	Com_Memset( &tess, 0, sizeof( tess ) );
	//Com_Memset( &glState, 0, sizeof( glState ) );

	if ( carryImages ) {
		tr.images = keptImages;
		tr_imagesCarried = qfalse;
	}

	// The sun, before there is a map to take one from.
	//
	// tr.sunDirection was written in exactly one place - RE_LoadWorldMap - and
	// read in three, one of which is the no-world branch of
	// R_SetupEntityLighting: the branch a model in a MENU takes. So between this
	// memset and the first map load the menu's light direction was the zero
	// vector, and the shader divided by its length. Measured on the bench: the
	// menu model comes back at exactly the ambient value and nothing else, 24948
	// pixels at 122, no shading anywhere on it. On a driver whose clamp() treats
	// the resulting NaN the other way it comes back at ambient plus directed,
	// which is 272 on a scale that stops at 255 - a menu model burnt to flat
	// white, reported from hardware and impossible to reproduce here.
	//
	// The shaders no longer divide by zero either, and that is the half of this
	// that makes the picture the same on every driver. This half is what makes
	// it the RIGHT picture: a menu model has a direction to be lit from now, so
	// it is shaded rather than flat.
	//
	// Same numbers RE_LoadWorldMap uses for a map that names no sun, because a
	// second set of defaults is a second thing to keep in step.
	tr.sunDirection[0] = 0.45f;
	tr.sunDirection[1] = 0.3f;
	tr.sunDirection[2] = 0.9f;
	VectorNormalize( tr.sunDirection );

#ifndef FINAL_BUILD
	if ( (intptr_t)tess.xyz & 15 ) {
		CL_RefPrintf(PRINT_WARNING, "tess.xyz not 16 byte aligned\n");
	}
#endif
	//
	// init function tables
	//
	for (i = 0; i < FUNCTABLE_SIZE; i++) {
#if 0
		if (i == 0) {
			tr.sinTable[i] = EPSILON;
		}
		else if (i == (FUNCTABLE_SIZE - 1)) {
			tr.sinTable[i] = -EPSILON;
		}
		else {
			tr.sinTable[i] = sin(DEG2RAD(i * 360.0f / ((float)(FUNCTABLE_SIZE - 1))));
		}
#else
		tr.sinTable[i] = sin( DEG2RAD( i * 360.0f / FUNCTABLE_SIZE ) + 0.0001f );
#endif
		tr.squareTable[i] = (i < FUNCTABLE_SIZE / 2) ? 1.0f : -1.0f;
		if (i == 0) {
			tr.sawToothTable[i] = EPSILON;
		}
		else {
			tr.sawToothTable[i] = (float)i / FUNCTABLE_SIZE;
		}
		tr.inverseSawToothTable[i] = 1.0f - tr.sawToothTable[i];
		if (i < FUNCTABLE_SIZE / 2) {
			if (i < FUNCTABLE_SIZE / 4) {
				if (i == 0) {
					tr.triangleTable[i] = EPSILON;
				}
				else {
					tr.triangleTable[i] = (float)i / (FUNCTABLE_SIZE / 4);
				}
			}
			else {
				tr.triangleTable[i] = 1.0f - tr.triangleTable[i - FUNCTABLE_SIZE / 4];
			}
		}
		else {
			tr.triangleTable[i] = -tr.triangleTable[i - FUNCTABLE_SIZE / 2];
		}
	}

	R_InitFogTable();
	R_ImageLoader_Init();
	R_NoiseInit();
	R_Register();

	// AFTER R_Register, NOT BEFORE IT. This sat beside R_ImageLoader_Init and
	// read r_imageThreads, which R_Register had not created yet - a null
	// dereference in the first ten lines of the renderer, and the lane found
	// it on the first run. Anything here that reads a cvar belongs below this
	// line.
	R_ImagePipeInit();

	max_polys = Q_min( r_maxpolys->integer, DEFAULT_MAX_POLYS );
	max_polyverts = Q_min( r_maxpolyverts->integer, DEFAULT_MAX_POLYVERTS );

	ptr = (byte *)R_Hunk_Alloc( 
		sizeof( *backEndData ) + 
		sizeof(srfPoly_t) * max_polys + 
		sizeof(polyVert_t) * max_polyverts +
		sizeof(Allocator) +
		PER_FRAME_MEMORY_BYTES,
		h_low);
	backEndData = (backEndData_t *)ptr;

	ptr = (byte *)(backEndData + 1);

	backEndData->polys = (srfPoly_t *)ptr;
	ptr += sizeof(*backEndData->polys) * max_polys;

	backEndData->polyVerts = (polyVert_t *)ptr;
	ptr += sizeof(*backEndData->polyVerts) * max_polyverts;

	backEndData->perFrameMemory = new(ptr) Allocator(ptr + sizeof(*backEndData->perFrameMemory), PER_FRAME_MEMORY_BYTES);
	
	R_InitNextFrame();

	for(i = 0; i < MAX_LIGHT_STYLES; i++)
	{
		RE_SetLightStyle(i, -1);
	}

	// A carried pool is already allocated and already full - see the note above
	// the memset. Allocating a new one here would strand every kept picture.
	if ( !carryImages ) {
		R_InitImagesPool();
	}

	vk_create_window();		// Vulkan

	// The VBO release used to be here, and here is too late: RE_Shutdown runs
	// before Hunk_Clear, and Hunk_Clear takes the VBO_t structures with it -
	// they are R_Hunk_Alloc'd - along with tr.numVBOs, which is how many there
	// were. By this line the count is zero and the loop frees nothing, while
	// the VkBuffers those structures described are still on the device. Moved
	// into RE_Shutdown, which is the last moment the bookkeeping still exists.

	R_Set2DRatio();
	R_InitImages();

	// The descriptor pool was reset while the renderer was down, so every
	// picture that survived the map change needs a set again - LOAD-07. Nothing
	// is uploaded; the VkImage and its view were never destroyed.
	R_RestoreKeptImages();


#ifdef _G2_GORE
	R_CreateGoreVBO();
#endif
	vk_create_pipelines();	// Vulkan

#ifdef VK_PBR_BRDFLUT
	vk_create_brfdlut();
#endif

	vk_set_clearcolor();

	R_InitShaders(qfalse);
	R_InitSkins();
	R_InitFonts();
	R_ModelInit();
	R_InitDecals();
	R_InitWorldEffects();
	RestoreGhoul2InfoArray();

	vk_debug("----- finished R_Init -----\n" );
}


// This need some tlc
/*
===============
RE_Shutdown
===============
*/
// LOADING A MAP: WHO OWNS WHAT, AND IN WHAT ORDER
//
// Four things happen, in this order, every time a map is loaded. Getting them
// wrong is how the first four crashes on real hardware happened, so the order
// is written down here rather than left to be reconstructed from call sites.
//
//   1. RE_Shutdown( 0, 0 )    from SV_SpawnServer.
//      Releases what the GPU holds: textures, pipelines, fonts, world effects,
//      the dissolve. tr itself is left alone.
//
//   2. Hunk_Clear             frees TAG_HUNKALLOC and TAG_HUNKMISCMODELS, and
//      then calls this function. Everything R_Hunk_Alloc ever returned stops
//      existing at that line: the world, its surfaces and its lightmap list,
//      every model_t, every shader_t, every skin_t, the shader text, the font
//      glyphs. This function's only job is that nothing points at any of it
//      afterwards.
//
//   3. re.SVModelInit()       from SV_SpawnServer, immediately after.
//      Puts the model list back into a valid empty state - it has to be here
//      and not later, because between this line and step 4 the server loads the
//      game library and spawns entities, and the game registers their models.
//      The renderer is otherwise empty for the whole of that window.
//
//   4. R_Init()               from RE_BeginRegistration, when the client
//      finally starts loading. Wipes tr a second time - the memset at the top
//      of it is not decoration - and rebuilds everything: images, shaders,
//      skins, fonts, models, decals, world effects.
//
// THE RULE. Between 2 and 4 the renderer has no shaders and no images, and
// callers reached in that window have to expect a miss rather than assume a
// result - see R_LoadMDXM, which is reached exactly there.
//
// AND THE CONSEQUENCE, which looks like a bug and is not one to fix here:
// anything the game registers in that window is thrown away at step 4. Measured
// on a map with no entities in it at all, G_ParseAnimFileSet precaches two
// skeletons and keeps their handles (NPC_stats.cpp asserts on the pair being
// consecutive); step 4 empties the model list under them and the next thing
// cgame registers takes handle 1. Multiplayer solved this with a second,
// server-side model list and a hunk mark to decide which one to use -
// G2_ShouldRegisterServer, which in this tree is stubbed to qfalse because
// single-player never had that mechanism. Vanilla single-player behaves exactly
// this way too, so the handles evidently are not dereferenced; it is written
// down here so that the next person to find it does not have to prove it twice.
//
// WHAT SURVIVES THE HUNK, and therefore must not be dropped by the wipe: the
// image pool (TAG_IMAGE_T), the Vulkan device state, and the model cache
// (TAG_MODEL_*), which step 3 clears deliberately. Anything else added to tr
// that is not hunk-allocated has to be added to the carry list below, or it
// leaks once per map load.
//
// WHAT POINTS INTO THE HUNK FROM OUTSIDE tr, and therefore cannot be reached by
// wiping tr, has to be told separately. Today that is three things, all in
// tr_shader.cpp, and each of them was a separate crash: the shader hash table,
// the shader text, and the index into that text.
// The half that has to run BEFORE the hunk is freed.
//
// tr.vbos[] and tr.ibos[] are R_Hunk_Alloc'd structures, and each one holds a
// VkBuffer and its allocation plus a staging pair. Those are device objects:
// the hunk describes them, it does not own them. Free the hunk first and the
// description is gone while the buffers are still on the device, with nothing
// left that knows they exist - which is what the validation layer was counting
// at vkDestroyDevice.
//
// RE_Shutdown releases them too, and on most paths runs first; this is for the
// paths where it does not. The first map load out of the menu is one: the
// client was never in a game, so CL_FlushMemory never ran, and the model VBO
// the menu built for its character went straight into the freed hunk.
void RE_HunkClearBegin( void )
{
	if ( vk.device == VK_NULL_HANDLE )
		return;

	// The buffers may still be referenced by the frame that just finished.
	vk_wait_idle();

#ifdef USE_VBO
	vk_release_vbo();
	vk_release_model_vbo();
#endif
}

void RE_HunkClear( void )
{
	extern void KillTheShaderHashTable( void );

	// The images do not die with the hunk. They are R_Z_Malloc'd under
	// TAG_IMAGE_T, which Hunk_Clear does not touch, and the hash table that
	// finds them is a file-static in vk_image.cpp that the wipe cannot reach
	// either. So they are all still there and still findable; the only thing
	// the wipe destroyed was tr's list of them.
	//
	// They do die with RE_Shutdown, which runs first on most paths - CL_MapLoading
	// takes the client through it - and takes the pool and the hash table
	// together. This carry is for the path where it does not: the first map load
	// out of the menu, where the client was never in a game. There the pool is
	// live and losing it would be the whole texture set.
	//
	// Losing that list leaks the entire texture set once per map load, and
	// costs more than memory: image_t::index is assigned from the pool's count,
	// so a restarted pool hands out indices that images already in the hash
	// table are using. Those indices address descriptor slots.
	//
	// Carried across, therefore. Everything else here did live in the hunk and
	// has to go. Only until step 4, which restarts the pool for real after
	// RE_Shutdown destroyed the textures it described - what this carry buys is
	// the window, where the game is registering models against a renderer that
	// otherwise has no idea what it owns.
	const image_pool_t images = tr.images;

	Com_Memset( &tr, 0, sizeof( tr ) );

	tr.images = images;

	// Four more point into the hunk from outside tr, so the wipe cannot reach
	// them either and each has to be told separately: the shader hash table,
	// the shader text, the index into that text, and the back end's own data
	// block. Two of the first three were crashes on real hardware, in that
	// order - clearing one only moved the fault along to the next.
	R_InitShaders( qtrue );
	KillTheShaderHashTable();

	// backEndData is R_Hunk_Alloc'd in R_Init and is a plain global, so it has
	// just become a pointer into freed memory. It is not idle in this window
	// either: registering a shader can call FixRenderCommandList, which writes
	// a terminator into the command list through this pointer, and the window
	// is full of shader registration - the server spawns entities and their
	// models bring their materials with them. Nulled rather than left, so that
	// anything else reaching for it in here says so instead of writing into
	// whatever now owns that memory.
	backEndData = NULL;
}

void RE_Shutdown( qboolean destroyWindow, qboolean restarting ) {
	vk_debug("RE_Shutdown( %i, %i )\n", destroyWindow, restarting);

	// The engine calls this on its way out of Com_Error, and one of the errors
	// it can be carrying is "this machine has no Vulkan driver" - raised from
	// inside vk_initialize, before there is an instance. Everything below wants
	// a device; without one it walks null function pointers and turns a message
	// the user could act on into a crash they cannot.
	if ( vk.instance == VK_NULL_HANDLE ) {
		for ( size_t i = 0; i < numCommands; i++ )
			Cmd_RemoveCommand( commands[i].cmd );

		// The crash handler stays installed here too - see vk_crash.cpp. This is
		// the path taken when there is no Vulkan driver at all, and a machine
		// that cannot start the renderer is exactly the machine whose next fault
		// is worth a report.
		Com_Memset( &tr, 0, sizeof( tr ) );
		Com_Memset( &backEnd, 0, sizeof( backEnd ) );
		Com_Memset( &tess, 0, sizeof( tess ) );
		tr.registered = qfalse;
		return;
	}

	for (size_t i = 0; i < numCommands; i++)
		Cmd_RemoveCommand(commands[i].cmd);

	R_ShutdownWorldEffects();
	R_ShutdownFonts();

	// Before the hunk goes, because the hunk is where the bookkeeping lives and
	// the device is where the buffers live. tr.vbos[] and tr.ibos[] are
	// R_Hunk_Alloc'd structures holding a VkBuffer and its allocation apiece,
	// plus a staging pair; Hunk_Clear frees the structures and RE_HunkClear
	// wipes the count, and after that nothing knows those buffers exist. The
	// validation layer counted them: two VkBuffer and two VkDeviceMemory left
	// undestroyed at vkDestroyDevice, once per model VBO that outlived a level
	// change. See backlog section 21.
	//
	// After the device is idle, because these buffers were referenced by the
	// command buffer of the frame that just finished, and vkDestroyBuffer on
	// one of those is its own spec violation.
#ifdef USE_VBO
	vk_wait_idle();
	vk_release_vbo();
	vk_release_model_vbo();
#endif

	// The wipe holds pointers to images and pipelines, both of which are about
	// to stop existing.
	R_DissolveShutdown();

	// contains vulkan resources/state, reinitialized on a map change.
	//if (tr.registered) {

		if (destroyWindow){
			//vk_delete_textures();

			if (restarting)
				SaveGhoul2InfoArray();
		}

		/*
		THE MAP CHANGE KEEPS ITS PICTURES - LOAD-07.

		destroyWindow is false exactly once: the RE_Shutdown( 0, 0 ) at the top
		of every map load. Everything else - a vid_restart, a quit, a device
		change - passes true, and those genuinely have to rebuild every image,
		because what they are changing IS the image: picmip, the colour depth,
		the device.

		A map change changes none of that. Measured on the 3070, two maps in one
		process: the second load spent 3026 ms decoding pictures the first one
		had already decoded, because this line destroyed every one of them.

		The generated ones still go - lightmaps belong to the map that made
		them - and the survivors lose their descriptor sets, because
		vk_release_resources resets the pool on the next line. R_RestoreKeptImages
		gives them new ones once the pool is back.
		*/
		if ( destroyWindow || !r_keepImages->integer ) {
			vk_delete_textures();
		} else {
			R_DropGeneratedImages();
		}

		// The pipelines survive a map change for the same reason the pictures do,
		// and for a shorter list of reasons - see vk_release_resources_ex.
		vk_release_resources_ex( ( !destroyWindow && r_keepImages->integer ) ? qtrue : qfalse );
	//}

	//vk_release_resources(); not merged yet (https://github.com/ec-/Quake3e/commit/d31b84ebf2ab702686e98dff40b7673473026b30)

	if (destroyWindow) {
		// WHICH OF THE THREE SHUTDOWNS. See vk_shutdown.
		//
		// restarting is false only when the client is shutting down for good,
		// and then the driver is left alone. A restart keeps the device: the
		// settings a vid_restart is asked for are pipelines, attachments and
		// images, and none of them is a reason to take the machine apart. The
		// four that are - r_device, r_hdr, r_uploadQueue, r_presentBits - are
		// latched on the device itself and are not reached from here yet.
		vk_shutdown( restarting ? VK_SHUTDOWN_RESTART : VK_SHUTDOWN_QUIT );
		Com_Memset(&glState, 0, sizeof(glState));

		if (destroyWindow && !restarting) {
			WIN_VK_DestroyWindow();
			Com_Memset(&glConfig, 0, sizeof(glConfig));
		}
	}

	tr.registered = qfalse;
	tr.inited = qfalse;
}

/*
=============
RE_EndRegistration

Touch all images to make sure they are resident
=============
*/
void RE_EndRegistration( void ) {
	// THE OTHER PLACE THE WINDOW CLOSES - LOAD-01. Registration can end without
	// a frame in between, and everything below walks the image set.
	R_ImagePipeDrain();

	vk_wait_idle();

	// WHAT THE ONE-SHOT COMMAND BUFFERS COST THIS LOAD - RG-08's evidence.
	//
	// Every vk_end_command_buffer submits on its own and then blocks the whole
	// queue until it is done, because the command buffer is freed immediately
	// afterwards and nothing else tracks it. Attachments, cubemaps, vertex
	// buffers, generated normal maps and any texture too large for the staging
	// buffer all go that way. How much that costs has never been counted, and
	// the decision to replace it should be made on the count.
	// AND WHAT DECODING THE PICTURES COST, which is the part of a load a job
	// pool could do on more than one thread. See the note in tr_image_load.cpp.
	R_ImageLoadReport();
	R_ImagePipeReport();
	R_RegisterBatchReport();
	R_ImageUploadCostReport();
	R_WorldLoadReport();
	R_ShaderCostReport();
	R_ModelCostReport();
	vk_pipeline_cost_report();
	vk_frame_cost_report();
	vk_buffer_cost_report();
	vk_staging_cost_report();
	FS_ReadProfileReport();

	if ( vk_one_shot_count > 0 ) {
		CL_RefPrintf( PRINT_ALL, "one-shot submits: %i, waited %i ms, worst %i ms in %s\n",
			vk_one_shot_count, vk_one_shot_wait_ms, vk_one_shot_worst_ms,
			vk_one_shot_worst_where ? vk_one_shot_worst_where : "?" );

		vk_one_shot_count = 0;
		vk_one_shot_wait_ms = 0;
		vk_one_shot_worst_ms = 0;
		vk_one_shot_worst_where = NULL;
	}

	// command buffer is not in recording state at this stage
	// so we can't issue RB_ShowImages() here.
	// moved to RB_SwapBuffers
}

void RE_GetLightStyle( int style, color4ub_t color )
{
	if (style >= MAX_LIGHT_STYLES)
	{
	    Com_Error( ERR_FATAL, "RE_GetLightStyle: %d is out of range", (int)style );
		return;
	}

	byteAlias_t *baDest = (byteAlias_t *)&color, 
				*baSource = (byteAlias_t *)&styleColors[style];
	baDest->i = baSource->i;
}

void RE_SetLightStyle( int style, int color )
{
	if (style >= MAX_LIGHT_STYLES)
	{
	    Com_Error( ERR_FATAL, "RE_SetLightStyle: %d is out of range", (int)style );
		return;
	}

	byteAlias_t *ba = (byteAlias_t *)&styleColors[style];
	if ( ba->i != color) {
		ba->i = color;
	}
}

static void SetRangedFog( float range ) { tr.rangedFog = range; }

// G2API_BoltMatrixReconstruction and G2API_BoltMatrixSPMethod were here, unused
// and unexported. Both set a global that multiplayer's G2API_GetBoltMatrix read
// once and cleared; single-player exports neither and calls neither, and the
// behaviour they selected is now simply what the function does. See the note
// there.

//extern float tr_distortionAlpha; //opaque
//extern float tr_distortionStretch; //no stretch override
//extern qboolean tr_distortionPrePost; //capture before postrender phase?
//extern qboolean tr_distortionNegate; //negative blend mode
static void SetRefractionProperties( float distortionAlpha, float distortionStretch, qboolean distortionPrePost, qboolean distortionNegate ) {
	//tr_distortionAlpha = distortionAlpha;
	//tr_distortionStretch = distortionStretch;
	//tr_distortionPrePost = distortionPrePost;
	//tr_distortionNegate = distortionNegate;
}

static float GetDistanceCull( void ) { return tr.distanceCull; }

static void GetRealRes( int *w, int *h ) {
	*w = glConfig.vidWidth;
	*h = glConfig.vidHeight;
}

extern void R_SVModelInit( void ); //tr_model.cpp
extern void R_AutomapElevationAdjustment( float newHeight ); //tr_world.cpp
extern qboolean R_InitializeWireframeAutomap( void ); //tr_world.cpp

extern qhandle_t RE_RegisterServerSkin( const char *name );

// How many distinct levels have been loaded this run.
//
// Not in tr, and that is the whole point: tr is wiped twice per map load, so a
// counter kept there reads zero every time it is asked. Both caches that age
// media by level - the model cache here and the sound cache in snd_dma.cpp,
// through re.RegisterMedia_GetLevel - compare an asset's last-used level
// against this one, and against a permanent zero nothing is ever older, so
// nothing was ever evicted.
static int	s_currentLevel = 0;

void C_LevelLoadBegin(const char *psMapName, ForceReload_e eForceReload)
{
	static char sPrevMapName[MAX_QPATH]={0};
	bool bDeleteModels = eForceReload == eForceReload_MODELS || eForceReload == eForceReload_ALL;

	if( bDeleteModels )
		CModelCache->DeleteAll();
	else if( Cvar_VariableIntegerValue( "sv_pure" ) )
		CModelCache->DumpNonPure();

	tr.numBSPModels = 0;

	/* If we're switching to the same level, don't increment current level */
	if (Q_stricmp( psMapName,sPrevMapName ))
	{
		Q_strncpyz( sPrevMapName, psMapName, sizeof(sPrevMapName) );
		s_currentLevel++;
	}
}

int C_GetLevel( void )
{
	return s_currentLevel;
}

// Whether the load that is finishing may close with a screen wipe. It arrives at
// the start of the load and is wanted at the end of it, which is the only reason
// it is a variable rather than an argument.
static qboolean	gbAllowScreenDissolve = qtrue;

void C_SetAllowScreenDissolve( qboolean allow )
{
	gbAllowScreenDissolve = allow;
}

void C_LevelLoadEnd( void )
{
	CModelCache->LevelLoadEnd( qfalse );
	SND_RegisterAudio_LevelLoadEnd( qfalse );

	// Before the music restarts, not after: starting the wipe is cheap, loading
	// the music is not, and the wipe's own clock does not start until the first
	// frame that draws it.
	if ( gbAllowScreenDissolve ) {
		RE_InitDissolve( qfalse );
	}

	S_RestartMusic();
}


// Declarations for the single-player export table below. These are not in any
// header: single-player's Ghoul2 API header does not declare the ragdoll and IK
// entries, and rd-vanilla declares them here too, for the same reason.
//
// Every signature is transcribed from the definition in our own sources, not
// from rd-vanilla. A declaration that disagrees with its definition compiles
// and then misbehaves, which is the most expensive way to be wrong in this
// port - see the project's phase 2 Ghoul2 notes.
extern qboolean	G2API_GetRagBonePos( CGhoul2Info_v &ghoul2, const char *boneName, vec3_t pos, vec3_t entAngles, vec3_t entPos, vec3_t entScale );
extern qboolean	G2API_RagEffectorGoal( CGhoul2Info_v &ghoul2, const char *boneName, vec3_t pos );
extern qboolean	G2API_RagEffectorKick( CGhoul2Info_v &ghoul2, const char *boneName, vec3_t velocity );
extern qboolean	G2API_RagForceSolve( CGhoul2Info_v &ghoul2, qboolean force );
extern qboolean	G2API_RagPCJConstraint( CGhoul2Info_v &ghoul2, const char *boneName, vec3_t min, vec3_t max );
extern qboolean	G2API_RagPCJGradientSpeed( CGhoul2Info_v &ghoul2, const char *boneName, const float speed );
extern qboolean	G2API_SetBoneIKState( CGhoul2Info_v &ghoul2, int time, const char *boneName, int ikState, sharedSetBoneIKStateParams_t *params );
extern qboolean	G2API_IKMove( CGhoul2Info_v &ghoul2, int time, sharedIKMoveParams_t *params );
extern void		G2API_SetRagDoll( CGhoul2Info_v &ghoul2, CRagDollParams *parms );
extern IGhoul2InfoArray &TheGhoul2InfoArray( void );

#ifdef G2_PERFORMANCE_ANALYSIS
extern void		G2Time_ResetTimers( void );
extern void		G2Time_ReportTimers( void );
#endif

// The weather system. Single-player reaches it through the export table; the
// renderer's own header declares only part of it.
extern bool		R_GetWindGusting( vec3_t atPoint );
extern bool		R_IsOutside( vec3_t pos );
extern float	R_IsOutsideCausingPain( vec3_t pos );
extern float	R_GetChanceOfSaberFizz( void );
extern bool		R_IsShaking( vec3_t pos );

#include "tr_sp_exports.h"

/*
@@@@@@@@@@@@@@@@@@@@@
GetRefAPI

@@@@@@@@@@@@@@@@@@@@@
*/
extern "C" {
Q_EXPORT refexport_t* QDECL GetRefAPI( int apiVersion ) {
	static refexport_t re;

	memset( &re, 0, sizeof( re ) );

	if ( apiVersion != REF_API_VERSION ) {
		vk_debug("Mismatched REF_API_VERSION: expected %i, got %i\n", REF_API_VERSION, apiVersion );
		return NULL;
	}

	// the RE_ functions are Renderer Entry points

	// Single-player's export table, in its own declaration order. It is not a
	// subset of multiplayer's - the two diverged in both directions - so this
	// is a second table rather than the first one with holes in it. It goes
	// away with the module boundary in 2.2, when the engine calls these
	// directly and there is no table to fill.
	//
	// The comments are single-player's own, carried over from the declaration.

	// called before the library is unloaded
	// if the system is just reconfiguring, pass destroyWindow = qfalse,
	// which will keep the screen from flashing to the desktop.
	re.Shutdown                               = RE_Shutdown;

	// All data that will be used in a level should be
	// registered before rendering any frames to prevent disk hits,
	// but they can still be registered at a later time
	// if necessary.
	//
	// BeginRegistration makes any existing media pointers invalid
	// and returns the current gl configuration, including screen width
	// and height, which can be used by the client to intelligently
	// size display elements
	re.BeginRegistration                      = RE_BeginRegistration;
	re.RegisterModel                          = RE_RegisterModel;
	re.RegisterSkin                           = RE_RegisterSkin;
	re.GetAnimationCFG                        = RE_GetAnimationCFG;
	re.RegisterShader                         = RE_RegisterShader;
	re.RegisterShaderNoMip                    = RE_RegisterShaderNoMip;
	re.GetShaderImageSize                     = R_GetShaderImageSize;
	re.LoadWorld                              = RE_LoadWorldMap;
	re.R_LoadImage                            = R_LoadImage;

	// these two functions added to help with the new model alloc scheme...
	//
	re.RegisterMedia_LevelLoadBegin           = RE_SP_RegisterMedia_LevelLoadBegin;
	re.RegisterMedia_LevelLoadEnd             = C_LevelLoadEnd;
	re.RegisterMedia_GetLevel                 = C_GetLevel;
	re.RegisterModels_LevelLoadEnd            = C_Models_LevelLoadEnd;
	re.RegisterImages_LevelLoadEnd            = C_Images_LevelLoadEnd;

	// the vis data is a large enough block of data that we go to the trouble
	// of sharing it with the clipmodel subsystem
	re.SetWorldVisData                        = RE_SetWorldVisData;

	// EndRegistration will draw a tiny polygon with each texture, forcing
	// them to be loaded into card memory
	re.EndRegistration                        = RE_EndRegistration;

	// a scene is built up by calls to R_ClearScene and the various R_Add functions.
	// Nothing is drawn until R_RenderScene is called.
	re.ClearScene                             = RE_ClearScene;
	re.AddRefEntityToScene                    = RE_AddRefEntityToScene;
	re.AddPolyToScene                         = RE_SP_AddPolyToScene;
	re.AddLightToScene                        = RE_AddLightToScene;
	re.RenderScene                            = RE_RenderScene;
	re.GetLighting                            = RE_GetLighting;

	re.SetColor                               = RE_SetColor;
	re.DrawStretchPic                         = RE_StretchPic;
	re.DrawRotatePic                          = RE_RotatePic;
	re.DrawRotatePic2                         = RE_RotatePic2;
	re.LAGoggles                              = RE_LAGoggles;
	re.Scissor                                = RE_Scissor;
	re.Set2DSpace                             = RE_Set2DSpace;
	re.Get2DSpace                             = RE_Get2DSpace;

	// Draw images for cinematic rendering, pass as 32 bit rgba
	re.DrawStretchRaw                         = RE_StretchRaw;
	re.UploadCinematic                        = RE_UploadCinematic;

	re.BeginFrame                             = RE_BeginFrame;

	// if the pointers are not NULL, timing info will be returned
	re.EndFrame                               = RE_EndFrame;

	re.ProcessDissolve                        = RE_ProcessDissolve;
	re.InitDissolve                           = RE_InitDissolve;


	// for use with save-games mainly...
	re.GetScreenShot                          = RE_GetScreenShot;

	// Filled for both games. The entries are declared unconditionally, the
	// functions are compiled unconditionally, and only Jedi Outcast's save code
	// calls them - so the #ifdef that used to be here bought a pair of null
	// pointers in one build and nothing else. It was the only place in this
	// renderer that knew which game it was drawing.
	re.SaveJPGToBuffer                        = RE_SaveJPGToBuffer;
	re.LoadJPGFromBuffer                      = LoadJPGFromBuffer;
	re.FreeImagePixels                        = R_ImageFreePixels;

	// this is so you can get access to raw pixels from a graphics format (TGA/JPG/BMP etc),
	//	currently only the save game uses it (to make raw shots for the autosaves)
	//
	re.TempRawImage_ReadFromFile              = RE_TempRawImage_ReadFromFile;
	re.TempRawImage_CleanUp                   = RE_TempRawImage_CleanUp;

	//misc stuff
	re.MarkFragments                          = R_MarkFragments;

	//model stuff
	re.LerpTag                                = RE_SP_LerpTag;
	re.ModelBounds                            = R_ModelBounds;

	re.GetLightStyle                          = RE_GetLightStyle;
	re.SetLightStyle                          = RE_SetLightStyle;

	re.GetBModelVerts                         = RE_GetBModelVerts;
	re.WorldEffectCommand                     = RE_WorldEffectCommand;
	re.GetModelBounds                         = RE_GetModelBounds;

	re.RegisterFont                           = RE_RegisterFont;

	re.Font_HeightPixels                      = RE_Font_HeightPixels;
	re.Font_StrLenPixels                      = RE_Font_StrLenPixels;
	re.Font_DrawString                        = RE_Font_DrawString;
	re.Font_StrLenChars                       = RE_Font_StrLenChars;
	re.Draw2DGeometry                         = RE_Draw2DGeometry;
	re.CreateRawImage                         = RE_CreateRawImage;
	re.UpdateRawImage                         = RE_UpdateRawImage;
	re.Font_Metrics                           = RE_Font_Metrics;
	re.Font_GlyphQuads                        = RE_Font_GlyphQuads;
	re.Language_IsAsian                       = Language_IsAsian;
	re.Language_UsesSpaces                    = Language_UsesSpaces;
	re.AnyLanguage_ReadCharFromString         = AnyLanguage_ReadCharFromString;
	re.AnyLanguage_ReadCharFromString2        = AnyLanguage_ReadCharFromString2;

	// Misc
	re.R_InitWorldEffects                     = R_InitWorldEffects;
	re.RE_HunkClearBegin = RE_HunkClearBegin;
	re.RE_HunkClear = RE_HunkClear;
	re.R_inPVS                                = RE_SP_inPVS;

	re.SVModelInit                            = R_SVModelInit;

	// Distortion effects
	re.tr_distortionAlpha                     = get_tr_distortionAlpha;
	re.tr_distortionStretch                   = get_tr_distortionStretch;
	re.tr_distortionPrePost                   = get_tr_distortionPrePost;
	re.tr_distortionNegate                    = get_tr_distortionNegate;

	// Weather effects
	re.GetWindVector                          = RE_SP_GetWindVector;
	re.GetWindGusting                         = RE_SP_GetWindGusting;
	re.IsOutside                              = R_IsOutside;
	re.IsOutsideCausingPain                   = R_IsOutsideCausingPain;
	re.GetChanceOfSaberFizz                   = R_GetChanceOfSaberFizz;
	re.IsShaking                              = RE_SP_IsShaking;
	re.AddWeatherZone                         = RE_AddWeatherZone;
	re.SetTempGlobalFogColor                  = R_SetTempGlobalFogColor;

	re.SetRangedFog                           = SetRangedFog;

	// GHOUL 2
	re.TheGhoul2InfoArray                     = TheGhoul2InfoArray;

	// GHOUL 2 API
	re.G2API_AddBolt                          = G2API_AddBolt;
	re.G2API_AddBoltSurfNum                   = G2API_AddBoltSurfNum;
	re.G2API_AddSurface                       = G2API_AddSurface;
	re.G2API_AnimateG2Models                  = G2API_AnimateG2Models;
	re.G2API_AttachEnt                        = G2API_AttachEnt;
	re.G2API_AttachG2Model                    = G2API_AttachG2Model;
	re.G2API_CollisionDetect                  = G2API_CollisionDetect;
	re.G2API_CleanGhoul2Models                = G2API_CleanGhoul2Models;
	re.G2API_CopyGhoul2Instance               = G2API_CopyGhoul2Instance;
	re.G2API_DetachEnt                        = G2API_DetachEnt;
	re.G2API_DetachG2Model                    = G2API_DetachG2Model;
	re.G2API_GetAnimFileName                  = G2API_GetAnimFileName;
	re.G2API_GetAnimFileNameIndex             = G2API_GetAnimFileNameIndex;
	re.G2API_GetAnimFileInternalNameIndex     = G2API_GetAnimFileInternalNameIndex;
	re.G2API_GetAnimIndex                     = G2API_GetAnimIndex;
	re.G2API_GetAnimRange                     = G2API_GetAnimRange;
	re.G2API_GetAnimRangeIndex                = G2API_GetAnimRangeIndex;
	re.G2API_GetBoneAnim                      = G2API_GetBoneAnim;
	re.G2API_GetBoneAnimIndex                 = G2API_GetBoneAnimIndex;
	re.G2API_GetBoneIndex                     = G2API_GetBoneIndex;
	re.G2API_GetBoltMatrix                    = G2API_GetBoltMatrix;
	re.G2API_GetGhoul2ModelFlags              = G2API_GetGhoul2ModelFlags;
	re.G2API_GetGLAName                       = G2API_GetGLAName;
	re.G2API_GetParentSurface                 = G2API_GetParentSurface;
	re.G2API_GetRagBonePos                    = G2API_GetRagBonePos;
	re.G2API_GetSurfaceIndex                  = G2API_GetSurfaceIndex;
	re.G2API_GetSurfaceName                   = G2API_GetSurfaceName;
	re.G2API_GetSurfaceRenderStatus           = G2API_GetSurfaceRenderStatus;
	re.G2API_GetTime                          = G2API_GetTime;
	re.G2API_GiveMeVectorFromMatrix           = G2API_GiveMeVectorFromMatrix;
	re.G2API_HaveWeGhoul2Models               = G2API_HaveWeGhoul2Models;
	re.G2API_IKMove                           = G2API_IKMove;
	re.G2API_InitGhoul2Model                  = G2API_InitGhoul2Model;
	re.G2API_IsPaused                         = G2API_IsPaused;
	re.G2API_ListBones                        = G2API_ListBones;
	re.G2API_ListSurfaces                     = G2API_ListSurfaces;
	re.G2API_LoadGhoul2Models                 = G2API_LoadGhoul2Models;
	re.G2API_LoadSaveCodeDestructGhoul2Info   = G2API_LoadSaveCodeDestructGhoul2Info;
	re.G2API_PauseBoneAnim                    = G2API_PauseBoneAnim;
	re.G2API_PauseBoneAnimIndex               = G2API_PauseBoneAnimIndex;
	re.G2API_PrecacheGhoul2Model              = G2API_PrecacheGhoul2Model;
	re.G2API_RagEffectorGoal                  = G2API_RagEffectorGoal;
	re.G2API_RagEffectorKick                  = G2API_RagEffectorKick;
	re.G2API_RagForceSolve                    = G2API_RagForceSolve;
	re.G2API_RagPCJConstraint                 = G2API_RagPCJConstraint;
	re.G2API_RagPCJGradientSpeed              = G2API_RagPCJGradientSpeed;
	re.G2API_RemoveBolt                       = G2API_RemoveBolt;
	re.G2API_RemoveBone                       = G2API_RemoveBone;
	re.G2API_RemoveGhoul2Model                = G2API_RemoveGhoul2Model;
	re.G2API_RemoveSurface                    = G2API_RemoveSurface;
	re.G2API_SaveGhoul2Models                 = G2API_SaveGhoul2Models;
	re.G2API_SetAnimIndex                     = G2API_SetAnimIndex;
	re.G2API_SetBoneAnim                      = G2API_SetBoneAnim;
	re.G2API_SetBoneAnimIndex                 = G2API_SetBoneAnimIndex;
	re.G2API_SetBoneAngles                    = G2API_SetBoneAngles;
	re.G2API_SetBoneAnglesIndex               = G2API_SetBoneAnglesIndex;
	re.G2API_SetBoneAnglesMatrix              = G2API_SetBoneAnglesMatrix;
	re.G2API_SetBoneAnglesMatrixIndex         = G2API_SetBoneAnglesMatrixIndex;
	re.G2API_SetBoneIKState                   = G2API_SetBoneIKState;
	re.G2API_SetGhoul2ModelFlags              = G2API_SetGhoul2ModelFlags;
	re.G2API_SetGhoul2ModelIndexes            = G2API_SetGhoul2ModelIndexes;
	re.G2API_SetLodBias                       = G2API_SetLodBias;
	re.G2API_SetNewOrigin                     = G2API_SetNewOrigin;
	re.G2API_SetRagDoll                       = G2API_SetRagDoll;
	re.G2API_SetRootSurface                   = G2API_SetRootSurface;
	re.G2API_SetShader                        = G2API_SetShader;
	re.G2API_SetSkin                          = G2API_SetSkin;
	re.G2API_SetSurfaceOnOff                  = G2API_SetSurfaceOnOff;
	re.G2API_SetTime                          = G2API_SetTime;
	re.G2API_StopBoneAnim                     = G2API_StopBoneAnim;
	re.G2API_StopBoneAnimIndex                = G2API_StopBoneAnimIndex;
	re.G2API_StopBoneAngles                   = G2API_StopBoneAngles;
	re.G2API_StopBoneAnglesIndex              = G2API_StopBoneAnglesIndex;

#ifdef _G2_GORE
	re.G2API_AddSkinGore                      = G2API_AddSkinGore;
	re.G2API_ClearSkinGore                    = G2API_ClearSkinGore;
#endif

	// Performance analysis (perform anal)
#ifdef G2_PERFORMANCE_ANALYSIS
	re.G2Time_ResetTimers                     = G2Time_ResetTimers;
	re.G2Time_ReportTimers                    = G2Time_ReportTimers;
#endif

	#ifdef _G2_GORE
	#endif // _SOF2

	return &re;
}

} //extern "C"
