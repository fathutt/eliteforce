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
#include "vk_fx.h"
#include "tr_dfw.h"
#include "tr_dfo.h"

#include <algorithm>
#include "tr_common.h"
#include "tr_WorldEffects.h"
#include "tr_cache.h"

glconfig_t	glConfig;
glconfigExt_t glConfigExt;
glstate_t	glState;
window_t	vidWindow;
glstatic_t	gls;


cvar_t	*r_detailTextures;

cvar_t	*r_znear;
cvar_t	*r_zproj;

cvar_t	*r_skipBackEnd;


cvar_t	*r_inGameVideo;
cvar_t	*r_fastsky;
cvar_t	*r_drawSun;
cvar_t	*r_skyClouds;
cvar_t	*r_skySun;
cvar_t	*r_skyPlanet;
cvar_t	*r_skyPlanetPreset;
cvar_t	*r_skyPlanetDir;
cvar_t	*r_skyPlanetRadius;
cvar_t	*r_skyPlanetSunDir;
cvar_t	*r_skyPlanetSpin;
cvar_t	*r_skyPlanetRings;
cvar_t	*r_dynamiclight;
// rjr - removed for hacking

cvar_t	*r_lodbias;
cvar_t	*r_worldLodDist;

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
cvar_t	*r_showcluster;

cvar_t	*r_surfaceSprites;
cvar_t	*r_surfaceSpritesCards;
cvar_t	*r_surfaceWeather;



cvar_t	*r_ext_multitexture;
cvar_t	*r_ext_texture_env_add;
cvar_t	*r_ext_texture_filter_anisotropic;


cvar_t	*r_smartpicmip;
cvar_t	*r_imagePipe;
cvar_t	*r_imageThreads;
cvar_t	*r_lazyPipelines;


cvar_t	*r_texturebits;

cvar_t	*r_lightmap;
cvar_t	*r_vertexLight;
cvar_t	*r_uiFullScreen;


cvar_t	*r_flares;
//cvar_t	*r_flareSize;
//cvar_t	*r_flareFade;
//cvar_t	*r_flareCoeff;

cvar_t	*r_colorMipLevels;
cvar_t	*r_picmip;
cvar_t	*r_showtris;
cvar_t	*r_debugEntities;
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
cvar_t	*r_liquidChroma;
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
cvar_t	*r_fullscreenRenderer;
cvar_t	*r_customwidthRenderer;
cvar_t	*r_customheightRenderer;
cvar_t	*r_offsetFactor;
cvar_t	*r_offsetUnits;
cvar_t	*r_gamma;
cvar_t	*r_lockpvs;
cvar_t	*r_noportals;
cvar_t	*r_portalOnly;

cvar_t	*r_lodCurveError;



cvar_t	*r_overBrightBits;
cvar_t	*r_mapOverBrightBits;

cvar_t	*r_debugSurface;
cvar_t	*r_simpleMipMaps;

cvar_t	*r_showImages;
cvar_t	*r_keepImages;
cvar_t	*r_keepImagesMB;
cvar_t	*r_vramBudgetMB;
cvar_t	*r_mipStreaming;
cvar_t	*r_mipStreamMinDim;
cvar_t	*r_nullGpu;

cvar_t	*r_ambientScale;
cvar_t	*r_directedScale;
cvar_t	*r_entityMinLight;
cvar_t	*r_sunLight;
cvar_t	*r_sunLightWorld;
cvar_t	*r_debugLight;
cvar_t	*r_debugView;
cvar_t	*r_debugSort;

cvar_t	*r_marksOnTriangleMeshes;

cvar_t	*cl_ratioFix;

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
cvar_t	*r_upscale;
cvar_t	*r_upscaleScale;
cvar_t	*r_fsrSharpness;

#ifdef HDR_DELUXE_LIGHTMAP
cvar_t	*r_deluxeMapping;
cvar_t	*r_deluxeSpecular;
#endif

cvar_t	*r_dlightScale;
cvar_t	*r_dlightIntensity;
cvar_t	*r_dlightFalloff;
cvar_t	*r_clusteredLights;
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
cvar_t	*r_dof;
cvar_t	*r_motionBlur;
cvar_t	*r_smaa;
cvar_t	*r_smaa_quality;
cvar_t	*r_godRays;
cvar_t	*r_godRaysIntensity;
cvar_t	*r_godRaysLights;
cvar_t	*r_godRaysLightsIntensity;
cvar_t	*r_heightFog;
cvar_t	*r_heightFogColor;
cvar_t	*r_heightFogDensity;
cvar_t	*r_heightFogFalloff;
cvar_t	*r_heightFogPlaneZ;
cvar_t	*r_heightFogStartDist;
cvar_t	*r_heightFogMaxOpacity;
cvar_t	*r_heightFogSkyBlend;
cvar_t	*r_heightFogSkyScatter;
cvar_t	*r_heightFogDlightScatter;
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
cvar_t	*r_characterShadows;
cvar_t	*r_characterContactShadow;
cvar_t	*r_headlight;
cvar_t	*r_headlightRadius;
cvar_t	*r_headlightOffset;
cvar_t	*r_headlightColor;
cvar_t	*r_lightCookies;
cvar_t	*r_headlightCookie;
cvar_t	*r_headlightCookieScale;
cvar_t	*r_headlightCookieSpeed;
cvar_t	*r_headlightCookieCone;
cvar_t	*r_headlightCookieContrast;
cvar_t	*r_headlightVolumetric;
cvar_t	*r_materialOverlays;
cvar_t	*r_debugOverlay;
cvar_t	*r_toneMap;
cvar_t	*r_toneMapExposure;
cvar_t	*r_filmFinish;
cvar_t	*r_filmHalation;
cvar_t	*r_filmGrain;
cvar_t	*r_filmGrade;
cvar_t	*r_filmVignette;
cvar_t	*r_filmChromatic;
cvar_t	*r_visorChromatic;
cvar_t	*r_visorHitChromatic;
cvar_t	*r_lut;
cvar_t	*r_lutIntensity;
cvar_t	*r_postProcessVolumes;
cvar_t	*r_retroEffects;
cvar_t	*r_ditherMode;
cvar_t	*r_crtScreens;
cvar_t	*r_charRimFill;
cvar_t	*r_autoThrusters;
cvar_t	*r_airParticles;
cvar_t	*r_airParticlesPreset;
cvar_t	*r_airParticlesDensity;
cvar_t	*r_hdrStats;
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
cvar_t  *r_parallaxMapping;
cvar_t  *r_forceParallaxBias;
cvar_t  *r_baseSpecular;
#ifdef VK_CUBEMAP
cvar_t	*r_cubeMapping;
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

cvar_t	*r_uiScale=nullptr;

cvar_t	*broadsword=nullptr;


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

// RB_ReadPixels

byte *RB_ReadPixels( int x, int y, int width, int height, size_t *offset, int *padlen, int lineAlign )
{
	byte *buffer, *bufstart;
	int bufAlign, linelen;
	int packAlign = 1;

	linelen = width * 3;

	bufAlign = MAX(packAlign, 16); // for SIMD

	// Allocate a few more bytes so that we can choose an alignment we like
	//buffer = R_Hunk_AllocateTempMemory(padwidth * height + *offset + bufAlign - 1);
	buffer = (byte*)R_Hunk_AllocateTempMemory((int)(width * height * 4 + *offset + bufAlign - 1));
	bufstart = (byte*)PADP((intptr_t)buffer + *offset, bufAlign);

	vk_read_pixels(bufstart, width, height);

	*offset = bufstart - buffer;
	*padlen = PAD(linelen, packAlign) - linelen;

	return buffer;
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

	FS_WriteFile(fileName, buffer, (int)(memcount + 18));

	R_Hunk_FreeTempMemory(allbuf);
}

/*
==================
R_TakeScreenshotPNG
==================
*/
void R_TakeScreenshotPNG( int x, int y, int width, int height, char *fileName ) {
	byte *buffer=nullptr;
	size_t offset=0;
	int padlen=0;

	buffer = RB_ReadPixels( x, y, width, height, &offset, &padlen, 0);
	RE_SavePNG( fileName, buffer + offset, width, height, 3 );
	R_Hunk_FreeTempMemory( buffer );
}

/*
==================
R_TakeScreenshotJPEG
==================
*/
void R_TakeScreenshotJPEG( int x, int y, int width, int height, char *fileName ) {
	byte *buffer;
	size_t offset = 0;
	int padlen;

	buffer = RB_ReadPixels(x, y, width, height, &offset, &padlen, 0);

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
			R_RemapShader(tr.shaders[num]->name, Cmd_Argv(1), nullptr);
		}
	}
}

void R_ClearRemaps_f( void ) {
	int num;

	for (num = 0; num < tr.numShaders; num++) {
		tr.shaders[num]->remappedShader = nullptr;
	}
}

// THE LIGHTING, ONE TERM AT A TIME
static const char *debugViewNames[] = {
	"off",
	"diffuse", "specular", "roughness", "ao",
	"normals", "normalmap", "lightdir", "viewdir", "tangents",
	"lightcolor", "ambient", "reflectance", "attenuation",
	"halfangle", "fd", "fs",
	"ne", "nl", "lh", "nh", "vh",
	"ibl", "clay"
};

const char *R_DebugViewName( int mode ) {
	if ( mode >= 0 && mode < (int)ARRAY_LEN( debugViewNames ) ) {
		return debugViewNames[mode];
	}
	return "unknown";
}

void R_TestCinematicUpload_f( void ) {
	tr.testCinematicUploadPending = qtrue;
}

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

// R_Dissolve_f
static void R_Dissolve_f( void )
{
	if ( !RE_InitDissolve( qfalse ) ) {
		CL_RefPrintf( PRINT_ALL, "dissolve: could not start\n" );
	}
}

// SHD-18: Manual shader hot-reload console command.
// Usage: r_reloadShaders [variant_or_path.spv]
static void R_ReloadShaders_f( void )
{
	if ( Cmd_Argc() >= 2 ) {
		RE_ReloadShaderSpv( Cmd_Argv( 1 ) );
	} else {
		RE_ReloadShaderPak();
	}
}

typedef struct consoleCommand_s {
	const char	*cmd;
	xcommand_t	func;
} consoleCommand_t;

static consoleCommand_t	commands[] = {
	{ "imagelist",			R_ImageList_f },
	{ "vramstats",			R_VramStats_f },
	{ "shaderlist",			R_ShaderList_f },
	{ "skinlist",			R_SkinList_f },
	{ "dissolve",			R_Dissolve_f },
	{ "fontlist",			R_FontList_f },
	{ "screenshot",			R_ScreenShot_f },
	{ "screenshot_png",		R_ScreenShot_f },
	{ "screenshot_tga",		R_ScreenShot_f },
	{ "gfxinfo",			GfxInfo_f },
	{ "r_we",				R_WorldEffect_f },
	{ "fog",				R_FogCommand_f },
	{ "heightfog",			R_HeightFogCommand_f },
	{ "skyplanet",			R_SkyPlanetCommand_f },
	{ "thruster",			R_ThrusterCommand_f },
	{ "lightcone",			R_LightConeCommand_f },
	//{ "imagecacheinfo",		RE_RegisterImages_Info_f },
	{ "modellist",			R_Modellist_f },
	//{ "modelcacheinfo",		RE_RegisterModels_Info_f },
	{ "remapSky",			R_RemapSkyShader_f },
	{ "clearRemaps",		R_ClearRemaps_f },
	{ "vkinfo",				vk_info_f },
	{ "debugview",			R_DebugView_f },
	{ "tris_count",			R_TrisCount_f },
	{ "hdrstats",			vk_hdr_stats_request_f },
	{ "r_clusterstats",		R_ClusterStats_f },
	{ "r_reloadShaders",	R_ReloadShaders_f },
	{ "r_testCinematicUpload", R_TestCinematicUpload_f }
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

	if ( current == nullptr )
		return;

	legacy = Cvar_VariableString( oldName );
	if ( legacy == nullptr || legacy[0] == '\0' )
		return;

	if ( strcmp( legacy, current->resetString ) == 0 )
		return;	// old name is at its default too, nothing to carry

	if ( strcmp( current->string, current->resetString ) != 0 )
		return;	// new name was set explicitly, leave it alone

	CL_RefPrintf( PRINT_ALL, "%s has been renamed to %s, carrying the value over\n",
		oldName, current->name );

	Cvar_Set( current->name, legacy );
}

// R_Register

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

		// A lever, not a feature.
		{ &r_vbo, "r_vbo", "1", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"keep world, Ghoul2 and mdv geometry in vertex buffers" },
		// Latched, because the staging command buffer and both semaphores are made
		// with the device.
		{ &r_toneMap, "r_toneMap", "2", CVAR_ARCHIVE_ND,
			"tone curve between the scene and the interface: 0 none, 1 Hable (Uncharted 2), 2 ACES fitted",
			0, 2, qtrue },
		// ONE, AND NOT THE TWO THAT TABLE POINTS AT, and the reason is that the
		// table was measured against a different pipeline.
		{ &r_toneMapExposure, "r_toneMapExposure", "1", CVAR_ARCHIVE_ND,
			"multiplier on light before the tone curve",
			0.05f, 16, qfalse },
		{ &r_filmFinish, "r_filmFinish", "1", CVAR_ARCHIVE,
			"35mm film post-finish before 2D HUD: 0 off, 1 subtle, 2 cinema",
			0, 2, qtrue },
		{ &r_filmHalation, "r_filmHalation", "0.35", CVAR_ARCHIVE_ND,
			"Kodak 5247 halation and 1/4 Pro-Mist veiling glare strength (0..1.5)",
			0.0f, 1.5f, qfalse },
		{ &r_filmGrain, "r_filmGrain", "0.24", CVAR_ARCHIVE_ND,
			"24Hz dual-scale 35mm organic film grain strength (0..1)",
			0.0f, 1.0f, qfalse },
		{ &r_filmGrade, "r_filmGrade", "0.35", CVAR_ARCHIVE_ND,
			"delicate 35mm film grading strength with neutral black point (0..1)",
			0.0f, 1.0f, qfalse },
		{ &r_filmVignette, "r_filmVignette", "0.18", CVAR_ARCHIVE_ND,
			"ultrawide-safe elliptical anamorphic vignette strength (0..1)",
			0.0f, 1.0f, qfalse },
		{ &r_filmChromatic, "r_filmChromatic", "0.12", CVAR_ARCHIVE_ND,
			"periphery-only lateral chromatic aberration strength (0..1, zero in center)",
			0.0f, 1.0f, qfalse },
		{ &r_visorChromatic, "r_visorChromatic", "1", CVAR_ARCHIVE_ND,
			"enable optical visor chromatic aberration hit pulse (0 off, 1 on)",
			0, 1, qtrue },
		{ &r_visorHitChromatic, "r_visorHitChromatic", "0", 0,
			"transient right-visor shield/health impact chromatic aberration pulse (0..0.5)",
			0.0f, 0.5f, qfalse },
		{ &r_lut, "r_lut", "", 0,
			"override 3D .cube color grading LUT name (empty = worldspawn / post_process_volume)" },
		{ &r_lutIntensity, "r_lutIntensity", "1.0", CVAR_ARCHIVE_ND,
			"3D .cube LUT color grading blend intensity (0..1)",
			0.0f, 1.0f, qfalse },
		{ &r_postProcessVolumes, "r_postProcessVolumes", "1", CVAR_ARCHIVE_ND,
			"enable zonal post_process_volume morphing (0 off, 1 on)",
			0, 1, qtrue },
		{ &r_retroEffects, "r_retroEffects", "0", CVAR_ARCHIVE_ND,
			"retro pixelation tier for 3D VFX (0 smooth default, -1 auto from dffx profile, 1 DF3, 2 DF2, 3 DF1)",
			-1, 3, qtrue },
		{ &r_ditherMode, "r_ditherMode", "-1", CVAR_ARCHIVE_ND,
			"ordered dithering mode (-1 auto from dffx profile, 0 off, 1 anti-banding, 2 Bayer 7-bit, 3 Bayer 6-bit)",
			-1, 3, qtrue },
		{ &r_crtScreens, "r_crtScreens", "1", CVAR_ARCHIVE_ND,
			"live CRT scanline and phosphor modulation on terminal/monitor materials (0 off, 1 on)",
			0, 1, qtrue },
		{ &r_charRimFill, "r_charRimFill", "0", CVAR_ARCHIVE_ND,
			"subtle shadow-only silhouette rim fill for skinned characters in darkness (0..1; 0 = off)",
			0.0f, 1.0f, qfalse },
		{ &r_autoThrusters, "r_autoThrusters", "1", CVAR_ARCHIVE_ND,
			"automatic 3D ion thruster plumes on .dfo spacecraft (0 off, 1 moving/flying ships, 2 always on)",
			0, 2, qtrue },
		{ &r_airParticles, "r_airParticles", "1", CVAR_ARCHIVE_ND,
			"atmospheric camera-centered 3D air particles lit by lightgrid and dlights (0 off, 1 on)",
			0, 1, qtrue },
		{ &r_airParticlesPreset, "r_airParticlesPreset", "", CVAR_NONE,
			"override atmospheric air_particles preset (empty = map/volume default, none, dust_motes, mist_motes, jungle_spores, ash_embers, snow_drift)" },
		{ &r_airParticlesDensity, "r_airParticlesDensity", "1.0", CVAR_ARCHIVE_ND,
			"atmospheric air_particles global density multiplier (0..2)",
			0.0f, 2.0f, qfalse },
		{ &r_hdrStats, "r_hdrStats", "0", 0,
			"measure pre-tonemap HDR scene buffer (>1.0 fraction and percentiles): 0 off, 1 every frame",
			0, 1, qtrue },

		// Automatic exposure: the multiplier above, worked out from how bright the
		// frame actually was rather than typed in.
		{ &r_autoExposure, "r_autoExposure", "1", CVAR_ARCHIVE_ND,
			"set the tone curve's exposure from the brightness of the frame",
			0, 1, qtrue },
		// Calibrated for Khronos PBR Neutral + linear HDR scenes: 0.16 inside a
		// narrow [0.72, 1.22] corridor eases bright/dark transitions without
		// jerking levels across cutscene camera cuts.
		{ &r_autoExposureKey, "r_autoExposureKey", "0.16", CVAR_ARCHIVE_ND,
			"the average brightness the exposure aims for",
			0.01f, 1, qfalse },
		// Per second, not per frame: a bench at thirty and a machine at two hundred
		// have to adapt at the same speed or the number measures the frame rate.
		{ &r_autoExposureSpeed, "r_autoExposureSpeed", "2", CVAR_ARCHIVE_ND,
			"how fast the exposure follows the scene, per second",
			0.05f, 100, qfalse },
		// Narrow corridor around 1.0 so calibrated PBR lighting stays consistent across
		// cutscene camera cuts while still easing bright-to-dark transitions.
		{ &r_autoExposureMin, "r_autoExposureMin", "0.72", CVAR_ARCHIVE_ND, "lower clamp on the auto-exposure multiplier applied to scene colour", 0.01f, 16, qfalse },
		{ &r_autoExposureMax, "r_autoExposureMax", "1.22", CVAR_ARCHIVE_ND, "upper clamp on the auto-exposure multiplier applied to scene colour", 0.01f, 64, qfalse },

		// The shadow map is an attachment, so its size is fixed when attachments
		// are made - and attachments are exactly what the TARGETS rung rebuilds.
		{ &r_ambientOcclusion, "r_ambientOcclusion", "1", CVAR_ARCHIVE_ND,
			"screen-space ambient occlusion computed from the depth buffer", 0, 1, qtrue },

		// IN WORLD UNITS, and this game's units are not the ones the technique
		// was published in. A player here is 64 units tall, so a metre is about
		// twenty-eight of them.
		{ &r_aoRadius, "r_aoRadius", "8", CVAR_ARCHIVE_ND,
			"how far, in world units, a surface may be and still occlude", 1, 128, qfalse },

		// The exponent on the finished term. One is the integral as it is and
		// everything else is taste - which is why it is a separate number from
		// the radius: one changes what is measured, the other how it is shown.
		{ &r_aoStrength, "r_aoStrength", "1", CVAR_ARCHIVE_ND,
			"exponent on the occlusion term; 1 is the integral as computed", 0.1f, 4, qfalse },

		// HOW MUCH OF IT REACHES THE FRAME, which is a different question from
		// either of the two above and the only one of the three that is a mix.
		{ &r_aoAmount, "r_aoAmount", "1", CVAR_ARCHIVE_ND,
			"how much of the occlusion term is multiplied into the frame", 0, 1, qfalse },

		{ &r_aoSlices, "r_aoSlices", "3", CVAR_ARCHIVE_ND,
			"how many planes the hemisphere is cut into", 1, 16, qtrue },
		{ &r_aoSteps, "r_aoSteps", "6", CVAR_ARCHIVE_ND,
			"how many samples along each plane", 1, 32, qtrue },

		// FX-03 / CAM-04: master user toggle for optical camera depth of field.
		// Lens focus parameters live per-frame in refdef_t; normal gameplay stays deep focus.
		{ &r_dof, "r_dof", "1", CVAR_ARCHIVE_ND,
			"allow optical camera depth of field in cutscenes and scopes (0 disables DoF)", 0, 1, qtrue },

		// FX-04: cheap camera-only motion blur via depth reprojection (off by default).
		{ &r_motionBlur, "r_motionBlur", "0", CVAR_ARCHIVE_ND,
			"camera-only motion blur strength (0 off, 0.5-1.0 subtle, max 1.5)", 0.0f, 1.5f, qfalse },

		// FX-06: spatial SMAA 1x post-process anti-aliasing (no temporal accumulation).
		{ &r_smaa, "r_smaa", "0", CVAR_ARCHIVE_ND,
			"enable spatial SMAA 1x anti-aliasing (0 off, 1 on)", 0, 1, qtrue },
		{ &r_smaa_quality, "r_smaa_quality", "2", CVAR_ARCHIVE_ND,
			"SMAA 1x quality preset: 0 low, 1 medium, 2 high, 3 ultra", 0, 3, qtrue },

		// VOL-27 / P4-3 (ENG-36): unified half-res volumetric height fog + sun & local light shafts.
		{ &r_godRays, "r_godRays", "1", CVAR_ARCHIVE_ND,
			"enable half-res screen-space volumetric sun godrays (0 off, 1 on)", 0, 1, qtrue },
		{ &r_godRaysIntensity, "r_godRaysIntensity", "1.0", CVAR_ARCHIVE_ND,
			"volumetric sun godrays brightness multiplier (0..4)", 0.0f, 4.0f, qfalse },
		{ &r_godRaysLights, "r_godRaysLights", "1", CVAR_ARCHIVE_ND,
			"enable volumetric light shafts from local shadow/cookie/volumetric projectors (0 off, 1 on)", 0, 1, qtrue },
		{ &r_godRaysLightsIntensity, "r_godRaysLightsIntensity", "1.0", CVAR_ARCHIVE_ND,
			"local volumetric light shaft brightness multiplier (0..4)", 0.0f, 4.0f, qfalse },
		{ &r_heightFog, "r_heightFog", "-1", CVAR_NONE,
			"volumetric exponential height fog (-1 map worldspawn auto, 0 force off, 1 force on)", -1, 1, qtrue },
		{ &r_heightFogColor, "r_heightFogColor", "0.14 0.20 0.24", CVAR_NONE,
			"volumetric height fog sRGB ambient color (r g b in 0..1)", 0, 0, qfalse },
		{ &r_heightFogDensity, "r_heightFogDensity", "0.0018", CVAR_NONE,
			"volumetric height fog base extinction density at/below planeZ (0..0.1)", 0.0f, 0.1f, qfalse },
		{ &r_heightFogFalloff, "r_heightFogFalloff", "0.006", CVAR_NONE,
			"volumetric height fog vertical exponential falloff above planeZ (0..0.2)", 0.0f, 0.2f, qfalse },
		{ &r_heightFogPlaneZ, "r_heightFogPlaneZ", "0.0", CVAR_NONE,
			"volumetric height fog world Z floor elevation", -65536.0f, 65536.0f, qfalse },
		{ &r_heightFogStartDist, "r_heightFogStartDist", "128.0", CVAR_NONE,
			"volumetric height fog near clear distance around camera in world units", 0.0f, 4096.0f, qfalse },
		{ &r_heightFogMaxOpacity, "r_heightFogMaxOpacity", "0.85", CVAR_NONE,
			"volumetric height fog opacity ceiling (0..0.98)", 0.0f, 0.98f, qfalse },
		{ &r_heightFogSkyBlend, "r_heightFogSkyBlend", "0.50", CVAR_NONE,
			"sky-tinted aerial perspective blend for distant height fog (0..1)", 0.0f, 1.0f, qfalse },
		{ &r_heightFogSkyScatter, "r_heightFogSkyScatter", "0.18", CVAR_NONE,
			"overcast hemispheric sky scatter added into outdoor height fog (0..1)", 0.0f, 1.0f, qfalse },
		{ &r_heightFogDlightScatter, "r_heightFogDlightScatter", "0.55", CVAR_NONE,
			"volumetric scattering of unshadowed blaster/saber dlights in height fog (0..2)", 0.0f, 2.0f, qfalse },

		// AT HALF THE WIDTH AND HALF THE HEIGHT, which is a quarter of the
		// work, and on by default.
		{ &r_aoHalf, "r_aoHalf", "1", CVAR_ARCHIVE_ND,
			"compute the occlusion term at half the width and height", 0, 1, qtrue },

		// NOT DEBUG CLUTTER, A WAY OF WORKING. A term multiplied into a frame
		// is a term nobody can read: three of the four wrong places the dynamic
		// light's colour was put looked entirely convincing in a finished frame
		// and were obviously wrong on their own.
		{ &r_aoDebug, "r_aoDebug", "0", CVAR_CHEAT,
			"draw the occlusion term instead of the frame (0 off, 1 scalar GTAO, 2 world-space bent normals)", 0, 2, qtrue },

		{ &r_shadowMapSize, "r_shadowMapSize", "1024", CVAR_ARCHIVE_ND,
			"resolution of the shadow map, one side in pixels",
			256, 4096, qtrue },

		// HOW MANY LIGHTS CAST AT ONCE, and until PBR-24 the answer was one and
		// there was no setting because there was nothing to set.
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
		// the screen or in world units.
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
		{ &r_sunShadowPad, "r_sunShadowPad", "2560", CVAR_ARCHIVE_ND,
			"how far behind the sun's volume a caster still reaches it, in world units",
			0, 16384, qfalse },

		// ENG-44 (BUG-12): Dynamic .dfo character/prop shadows (dlight + sun + baked-map
		// dynamic sun tile) and smooth analytical foot contact grounding AO.
		{ &r_characterShadows, "r_characterShadows", "1", CVAR_ARCHIVE_ND,
			"enable dynamic .dfo character and prop shadow casters (0=off, 1=on)",
			0, 1, qtrue },
		{ &r_characterContactShadow, "r_characterContactShadow", "1", CVAR_ARCHIVE_ND,
			"enable analytical foot contact grounding AO under characters (0=off, 1=on)",
			0, 1, qtrue },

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
		// forward, left, up.
		{ &r_headlightOffset, "r_headlightOffset", "16 0 0", CVAR_CHEAT,
			"where the camera light sits: forward, left, up" },

		// HOW BRIGHT IT IS, and it is a separate number from the radius because
		// of a defect rather than a preference.
		{ &r_headlightColor, "r_headlightColor", "1 1 1", CVAR_CHEAT,
			"the camera light's colour: red, green, blue" },

		// ENG-34: Procedural Light Cookies / Gobos & single-pass dynamic PBR overlays.
		{ &r_lightCookies, "r_lightCookies", "1", CVAR_ARCHIVE_ND,
			"enable procedural Light Cookies / Gobos on dynamic lights (0=off, 1=on)", 0, 1, qtrue },
		{ &r_headlightCookie, "r_headlightCookie", "", CVAR_CHEAT,
			"optional gobo mask on r_headlight: grate, blinds, fan, caustics, imperial, spot" },
		{ &r_headlightCookieScale, "r_headlightCookieScale", "3.0", CVAR_CHEAT,
			"spatial pattern scale for r_headlightCookie", 0.25f, 32.0f, qfalse },
		{ &r_headlightCookieSpeed, "r_headlightCookieSpeed", "0.0", CVAR_CHEAT,
			"animation speed for r_headlightCookie (0 = pattern default)", -16.0f, 16.0f, qfalse },
		{ &r_headlightCookieCone, "r_headlightCookieCone", "75.0", CVAR_CHEAT,
			"full spotlight cone angle in degrees for r_headlightCookie (0 = omni)", 0.0f, 180.0f, qfalse },
		{ &r_headlightCookieContrast, "r_headlightCookieContrast", "0.90", CVAR_CHEAT,
			"modulation contrast for r_headlightCookie [0..1]", 0.0f, 1.0f, qfalse },
		{ &r_headlightVolumetric, "r_headlightVolumetric", "0.0", CVAR_CHEAT,
			"explicit volumetric light shaft intensity on r_headlight (0..4; auto 1.0 when cookie is set)", 0.0f, 4.0f, qfalse },
		{ &r_materialOverlays, "r_materialOverlays", "1", CVAR_ARCHIVE_ND,
			"enable single-pass dynamic PBR overlays for Force/shock/scorch effects (0=off, 1=on)", 0, 1, qtrue },
		{ &r_debugOverlay, "r_debugOverlay", "0", CVAR_CHEAT,
			"preview PBR material overlay on entities (0=off, 1=shock, 2=protect, 3=absorb, 4=rage/drain, 5=scorch, 6=tech)", 0, 6, qtrue },

		// Decided per draw rather than at shader load, deliberately: that is what
		// lets one run draw the same room both ways and subtract the two frames.
		// r_liquids is the precedent and the reason is the same.
		{ &r_fakeLightVolumes, "r_fakeLightVolumes", "0", CVAR_ARCHIVE_ND,
			"draw the hand-built light beams retail maps carry as geometry" },
		{ &r_uploadQueue, "r_uploadQueue", "1", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"upload textures through a second command buffer instead of blocking the frame" },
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
		{ &r_lazyPipelines, "r_lazyPipelines", "0", CVAR_ARCHIVE_ND, "build a Vulkan pipeline on the first draw that needs it (0 prewarms during map load to avoid combat hitches)" },
		{ &r_colorMipLevels, "r_colorMipLevels", "0", CVAR_NONE, "tints each generated mip level to show which one a surface is using" },
		{ &r_detailTextures, "r_detailtextures", "1", CVAR_ARCHIVE_ND|CVAR_LATCH, "0 drops stages marked detail when a material finishes parsing" },
		{ &r_texturebits, "r_texturebits", "0", CVAR_ARCHIVE_ND, "texture depth at upload: 16 or less packs to 16-bit, anything else is 32" },
		{ &r_overBrightBits, "r_overBrightBits", "0", CVAR_ARCHIVE_ND|CVAR_LATCH, "overbright shift in bits; 0 is the only value this renderer can honour" },
		// Two, which is what the maps were lit for.
		{ &r_mapOverBrightBits, "r_mapOverBrightBits", "2", CVAR_ARCHIVE_ND|CVAR_LATCH,
			"how much brighter the map is drawn than its lightmap says" },
		{ &r_simpleMipMaps, "r_simpleMipMaps", "1", CVAR_ARCHIVE_ND, "1 builds mip levels with a 2x2 box filter, 0 with a wider one" },
		{ &r_vertexLight, "r_vertexLight", "0", CVAR_ARCHIVE|CVAR_LATCH, "1 lights the world from vertex colours instead of lightmaps, and drops dlights" },
		{ &r_uiFullScreen, "r_uifullscreen", "0", CVAR_NONE, "1 keeps a material's lightmap stages even with r_vertexLight on" },

		{ &r_fullbright, "r_fullbright", "0", CVAR_ARCHIVE_ND, "lightmaps white and the light grid full, so everything is evenly lit" },
		{ &r_lodCurveError, "r_lodCurveError", "250", CVAR_ARCHIVE_ND, "how much error a curved surface may have before it is subdivided further" },
		{ &r_lodbias, "r_lodbias", "0", CVAR_ARCHIVE_ND, "added to the model detail level chosen; higher means coarser models" },
		{ &r_worldLodDist, "r_worldLodDist", "4000", CVAR_ARCHIVE_ND, "distance in units where distant world clusters switch to coarser LOD (0 disables)" },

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
		{ &r_textureMode, "r_textureMode", "GL_NEAREST_MIPMAP_NEAREST", CVAR_ARCHIVE, "texture filter, by its OpenGL name, from GL_NEAREST to GL_LINEAR_MIPMAP_LINEAR (ART-01 default: crisp nearest + 16x aniso)" },
		{ &r_swapIntervalRenderer, "r_swapInterval", "0", CVAR_ARCHIVE_ND,
			"vertical sync: 0 off, 1 on, 2 adaptive, 3 mailbox" },
		// Registering a cvar marks it modified, and the first frame would otherwise
		// rebuild a swapchain that was built moments ago with this very value.
		// Measured: "rebuilding the swapchain only" in every log, once, at startup.

		{ &r_modeRenderer, "r_mode", "-2", CVAR_ARCHIVE, "window size: -2 the desktop, -1 r_customwidth by r_customheight, 0 and up a mode" },
		{ &r_fullscreenRenderer, "r_fullscreen", "0", CVAR_ARCHIVE, "0 windowed, non-zero fullscreen" },
		{ &r_customwidthRenderer, "r_customwidth", "1600", CVAR_ARCHIVE, "window width in pixels, used when r_mode is -1" },
		{ &r_customheightRenderer, "r_customheight", "1024", CVAR_ARCHIVE, "window height in pixels, used when r_mode is -1" },
		{ &r_gamma, "r_gamma", "1", CVAR_ARCHIVE_ND, "display gamma, 0.5 to 3" },
		{ &r_ambientScale, "r_ambientScale", "0.6", CVAR_NONE, "scales entity ambient light from the light grid; -1 forces fullbright instead" },
		{ &r_directedScale, "r_directedScale", "1", CVAR_NONE, "scales the directed light on entities; 1 leaves the grid's own value" },

		// THE ADD THAT EVERY MODEL GETS, ALWAYS - now a number instead of a
		// constant, and the default is the constant so nothing moves.
		{ &r_entityMinLight, "r_entityMinLight", "0", CVAR_ARCHIVE_ND,
			"light added to every model's ambient whatever the map says, 0..255; 32 is id Tech 3's constant" },

		// THE SUN, REACHING A MODEL - PBR-37, first piece.
		{ &r_sunLight, "r_sunLight", "1", CVAR_ARCHIVE_ND,
			"how much of the map's own sun reaches models; 0 is the old behaviour, where it reached nothing" },

		// THE SAME SUN, ON THE WORLD - PBR-37, second piece.
		{ &r_sunLightWorld, "r_sunLightWorld", "1", CVAR_ARCHIVE_ND,
			"how much of the map's own sun is added to world surfaces at runtime; the lightmap already holds a clipped copy of it" },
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
		{ &r_vramBudgetMB, "r_vramBudgetMB", "0", CVAR_ARCHIVE_ND,
			"AST-39 VRAM budget cap in MiB (0 = auto 80%% of VMA device-local heap budget)", 0, 65536, qtrue },
		{ &r_mipStreaming, "r_mipStreaming", "1", CVAR_ARCHIVE_ND,
			"AST-39 LRU/MRU KTX2/BC7 mip streaming under VRAM pressure (0 off, 1 on)", 0, 1, qtrue },
		{ &r_mipStreamMinDim, "r_mipStreamMinDim", "128", CVAR_ARCHIVE_ND,
			"AST-39 minimum resident width/height floor in pixels for demoted KTX2 textures", 16, 1024, qtrue },
		{ &r_nullGpu, "r_nullGpu", "0", CVAR_INIT, "run without a window or Vulkan device (null renderer for headless tests)" },
		{ &r_debugLight, "r_debuglight", "0", CVAR_TEMP, "prints the ambient and directed light worked out for each lit entity" },
		{ &r_debugView, "r_debugView", "0", CVAR_TEMP,
			"show one term of the lighting instead of the frame; \"debugview\" lists them" },
		{ &r_skyClouds, "r_skyClouds", "1", CVAR_ARCHIVE_ND,
			"2.5D procedural drifting sky clouds: 0 off, 1 DFW skies, 2 force on all skies", 0, 2, qtrue },
		{ &r_skySun, "r_skySun", "1", CVAR_ARCHIVE_ND,
			"analytical HDR sun disc and Mie corona in sky shader: 0 off, 1 auto, 2 force", 0, 2, qtrue },
		{ &r_skyPlanet, "r_skyPlanet", "0", CVAR_TEMP,
			"SKY-15 procedural orbital planet sky: -1 disable, 0 auto from DFW, 1 deep-space orbital, 2 ground-sky overlay", -1, 2, qtrue },
		{ &r_skyPlanetPreset, "r_skyPlanetPreset", "", CVAR_TEMP,
			"SKY-15 orbital planet preset (gas_amber, gas_crimson, ice_moon, ecumenopolis, gas_teal, arid_red, terrestrial)" },
		{ &r_skyPlanetDir, "r_skyPlanetDir", "", CVAR_TEMP,
			"SKY-15 orbital planet direction override \"x y z\"" },
		{ &r_skyPlanetRadius, "r_skyPlanetRadius", "0", CVAR_TEMP,
			"SKY-15 orbital planet angular half-angle in degrees (0 = default, 2..80)", 0, 80, qfalse },
		{ &r_skyPlanetSunDir, "r_skyPlanetSunDir", "", CVAR_TEMP,
			"SKY-15 orbital planet sun direction override \"x y z\"" },
		{ &r_skyPlanetSpin, "r_skyPlanetSpin", "-1", CVAR_TEMP,
			"SKY-15 orbital planet axial spin speed rad/s (<0 = default)", -1, 5, qfalse },
		{ &r_skyPlanetRings, "r_skyPlanetRings", "-1", CVAR_TEMP,
			"SKY-15 orbital planet ring outer radius (<0 = default, 0 = off, >1.35 = on)", -1, 5, qfalse },
		{ &r_debugSort, "r_debugSort", "0", CVAR_CHEAT, "draw only surfaces at or below this sort key, which is how a sorting question gets an answer" },
		// NOT LATCHED, AND IT NEVER NEEDED TO BE. Every read of this cvar is
		// in a frame: R_AddWorldSurface asks it per surface per frame, the
		// backend asks it before it draws the sprites, and RE_BeginFrame
		// already empties the group list when it changes. The latch charged a
		// video restart for a value that is re-read fifty times a second.
		{ &r_surfaceSprites, "r_surfaceSprites", "1", CVAR_ARCHIVE_ND, "grass and foliage: 0 off, 1 on, 2 also merges the draw commands", 0, 2, qtrue },
		{ &r_surfaceSpritesCards, "r_surfaceSpritesCards", "2", CVAR_ARCHIVE_ND,
			"vertical grass sprite geometry: 1 single billboard, 2 crossed X (cross2), 3 3-card star (star3)", 1, 3, qtrue },
		{ &r_surfaceWeather, "r_surfaceWeather", "0", CVAR_TEMP, "how dense the weather layer on surface sprites is; zero switches it off" },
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
		{ &r_portalOnly, "r_portalOnly", "0", CVAR_CHEAT, "draw only what is seen through a portal, and nothing of the room you are standing in" },
		{ &r_skipBackEnd, "r_skipBackEnd", "0", CVAR_CHEAT, "build the frame and never submit it, which separates what the front end costs from what the back end does" },
		{ &r_norefresh, "r_norefresh", "0", CVAR_CHEAT, "run the frame without drawing it, which separates what the renderer costs from what everything else does" },
		{ &r_drawentities, "r_drawentities", "1", CVAR_CHEAT, "draw entities - models, effects, the player - or leave the world bare" },
		{ &r_nocull, "r_nocull", "0", CVAR_CHEAT, "skip frustum culling and draw everything, which is the control for every question about culling" },
		{ &r_novis, "r_novis", "0", CVAR_CHEAT, "ignore the map's visibility data and let culling do the work alone" },
		{ &r_showcluster, "r_showcluster", "0", CVAR_CHEAT, "print which PVS cluster the camera is in as it changes" },
		{ &r_speeds, "r_speeds", "0", CVAR_CHEAT, "print per-frame counts - surfaces, vertices, culling - instead of drawing quietly" },
		{ &r_debugSurface, "r_debugSurface", "0", CVAR_CHEAT, "draw the collision hull of the surface under the crosshair" },
		{ &r_showtris, "r_showtris", "0", CVAR_NONE, "draw the wireframe over the scene" },
		{ &r_debugEntities, "r_debugEntities", "0", CVAR_NONE, "print what the game hands the renderer for each model, once per distinct shape" },
		{ &r_showsky, "r_showsky", "0", CVAR_CHEAT, "draw the sky in front of everything instead of behind it, which is how you see where it actually is" },
		// Which screen wipe to use, or -1 for the random pick the game makes.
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
		{ &r_liquidFoam, "r_liquidFoam", "0", CVAR_ARCHIVE_ND,
			"how wide the band of foam at the shore is, in world units (0 = off)",
			0, 512, qfalse },
		{ &r_liquidRefract, "r_liquidRefract", "24", CVAR_ARCHIVE_ND,
			"how far a liquid surface bends what is seen through it",
			0, 256, qfalse },
		{ &r_liquidChroma, "r_liquidChroma", "0.50", CVAR_ARCHIVE_ND,
			"chromatic dispersion strength on water refraction and shallow caustics",
			0, 2, qfalse },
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
			"how much of the chromatic caustic web is applied under a clear liquid surface",
			0, 1.5f, qfalse },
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
		{ &r_marksOnTriangleMeshes, "r_marksOnTriangleMeshes", "1", CVAR_ARCHIVE_ND, "1 puts decals on triangle mesh surfaces (required for .dfw maps)" },
		{ &cl_ratioFix, "cl_ratioFix", "1", CVAR_ARCHIVE, "" },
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
		// Default on (DF3-World-Visual-Language section 3.9): with threshold 1.2
		// and knee 0.15*threshold in bloom.frag, extraction starts at 1.02 linear
		// so SDR surfaces remain untouched and only HDR emissives/sun bloom.
		{ &r_bloom, "r_bloom", "1", CVAR_ARCHIVE_ND, "Enable bloom effect", 0, 1, qtrue },
		// PBR-31: linear HDR threshold (1.2 with 15% soft-knee -> 1.02 onset).
		{ &r_bloom_threshold, "r_bloom_threshold", "1.2", CVAR_ARCHIVE_ND,
			"Linear HDR brightness threshold to extract to bloom texture, default is 1.2",
			0.01f, 16.0f, qfalse },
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
		{ &r_dlightScale, "r_dlightScale", "1.0", CVAR_ARCHIVE_ND, "scales dynamic light radius, 0.1 to 1 of what was asked for", 0.1f, 1, qfalse },
		{ &r_dlightIntensity, "r_dlightIntensity", "1.0", CVAR_ARCHIVE_ND, "scales dynamic light colour, 0.1 to 1", 0.1f, 1, qfalse },

		// HOW A DYNAMIC LIGHT FALLS OFF, and there are two answers because one
		// of them is what the art was made for and the other is what light
		// does.
		{ &r_dlightFalloff, "r_dlightFalloff", "1", CVAR_ARCHIVE_ND,
			"dynamic light falloff: 0 id Tech 3, 1 inverse square with a window",
			0, 1, qtrue },

		{ &r_dlightSaturation, "r_dlightSaturation", "1", CVAR_ARCHIVE_ND, "lerps dynamic light colour toward grey, 0 grey to 1 unchanged", 0, 1, qfalse },

		// CLUSTERED LIGHTING, and it is a switch rather than a setting because
		// there is nothing to tune: on and off have to draw the same picture.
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
		{ &r_parallaxMapping, "r_parallaxMapping", "1", CVAR_ARCHIVE, "enable parallax occlusion mapping on normalHeightMap (_nh) materials", 0, 1, qtrue },
		{ &r_forceParallaxBias, "r_forceParallaxBias", "0.0", CVAR_ARCHIVE, "global height bias offset added to material parallaxBias", -1.0, 1.0, qfalse },
		{ &r_baseSpecular, "r_baseSpecular", "0.04", CVAR_ARCHIVE | CVAR_LATCH, "default specular reflectance for PBR stages, 0.04 being the dielectric value" },
#ifdef VK_CUBEMAP
		{ &r_cubeMapping, "r_cubeMapping", "1", CVAR_ARCHIVE | CVAR_LATCH, "image-based lighting from cubemaps and global sky IBL fallback" },
#endif
#endif


		// THE RENDER SIZE GROUP, and none of the four is latched any more.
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
		{ &r_upscale, "r_upscale", "0", CVAR_ARCHIVE_ND,
			"spatial upscaler (PRF-04): 0=off, 1=Lanczos2, 2=AMD FSR 1.0 (EASU+RCAS)",
			0, 2, qtrue },
		{ &r_upscaleScale, "r_upscaleScale", "1.0", CVAR_ARCHIVE_ND,
			"internal render scale for r_upscale when r_renderScale is 0 (0.50..1.00)",
			0.5f, 1.0f, qfalse },
		{ &r_fsrSharpness, "r_fsrSharpness", "0.2", CVAR_ARCHIVE_ND,
			"AMD FSR 1.0 RCAS sharpening attenuation in stops (0=max, 0.2=default, 2=softest)",
			0.0f, 2.0f, qfalse },

	/*
	Ghoul2 Insert Start
	*/
#ifdef _DEBUG
#endif
		// Ghoul2's own knobs, back from the single-player renderer this one
		// replaced.
		{ &r_uiScale, "r_uiScale", "1", CVAR_ARCHIVE, "Size of the head-up display, 0.5 to 2", 0.5f, 2.0f, qfalse },


		// The last of the five Ghoul2 knobs, and the one that lets section 3 ask
		// "is the jitter in the animation or in the clock feeding it" without a code
		// change. Default 2 is exactly what this renderer did before the cvar
		// existed, so nothing moves until somebody turns it.
		{ &broadsword, "broadsword", "0", CVAR_ARCHIVE_ND, "the ragdoll system (disabled until PHY-04 Jolt ragdoll is implemented)" },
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

		if ( c->dst != nullptr )
			*c->dst = v;

		if ( c->rangeMin != c->rangeMax )
			Cvar_CheckRange( v, c->rangeMin, c->rangeMax, c->rangeIntegral );
	}

	// Registering a cvar counts as changing it, and these are the ones something
	// watches for a change: the video mode group drives vid_restart, the texture
	// group drives a texture reload. Left set, every one of them would fire once
	// on the first frame of every run.
	r_swapIntervalRenderer->modified = qfalse;
	r_modeRenderer->modified = qfalse;
	r_fullscreenRenderer->modified = qfalse;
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
	r_upscale->modified = qfalse;
	r_upscaleScale->modified = qfalse;
	r_fsrSharpness->modified = qfalse;
	r_bloom_threshold->modified = qfalse;
	r_bloom_intensity->modified = qfalse;
	r_picmip->modified = qfalse;
	r_texturebits->modified = qfalse;
	r_smartpicmip->modified = qfalse;
	r_roundImagesDown->modified = qfalse;
	r_nomip->modified = qfalse;
	r_colorMipLevels->modified = qfalse;
	r_simpleMipMaps->modified = qfalse;
	r_surfaceSprites->modified = qfalse;

	// Old spellings, carried over when nobody has set the new one. Has to come
	// after the table, because it reads the value the registration above put in.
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
	// THE IMAGE POOL IS CARRIED ACROSS THIS MEMSET - LOAD-07.
	const image_pool_t	keptImages = tr.images;
	const qboolean		carryImages = tr_imagesCarried;

#ifdef USE_VBO
	if ( vk.device != VK_NULL_HANDLE && ( tr.numVBOs > 0 || tr.numIBOs > 0 ) ) {
		vk_wait_idle();
		vk_release_model_vbo();
	}
#endif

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
		tr.sinTable[i] = sin( DEG2RAD( i * 360.0f / FUNCTABLE_SIZE ) + 0.0001f );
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

	max_polys = Q_max( r_maxpolys->integer, DEFAULT_MAX_POLYS );
	max_polyverts = Q_max( r_maxpolyverts->integer, DEFAULT_MAX_POLYVERTS );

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


	vk_create_pipelines();	// Vulkan

#ifdef VK_PBR_BRDFLUT
	vk_create_brfdlut();
#endif

	vk_set_clearcolor();

	R_InitShaders(qfalse);
	R_DfoInit();
	R_InitSkins();
	R_InitFonts();
	R_ModelInit();
	R_InitWorldEffects();
	TheGhoul2InfoArray();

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
	vk_release_model_vbo();
#endif
}

void RE_HunkClear( void )
{
	// The images do not die with the hunk.
	const image_pool_t images = tr.images;

	Com_Memset( &tr, 0, sizeof( tr ) );

	tr.images = images;

	// Clear renderer-side tables that point into the hunk outside tr.
	R_InitShaders( qtrue );
	R_DfoClearForHunk();
	R_ForgetMissingImages();
	RE_ClearDecals();
	RE_ClearWaterRipples();

	// backEndData is R_Hunk_Alloc'd in R_Init and is a plain global, so it has
	// just become a pointer into freed memory. It is not idle in this window
	// either: registering a shader can call FixRenderCommandList, which writes
	// a terminator into the command list through this pointer, and the window
	// is full of shader registration - the server spawns entities and their
	// models bring their materials with them. Nulled rather than left, so that
	// anything else reaching for it in here says so instead of writing into
	// whatever now owns that memory.
	backEndData = nullptr;
}

void RE_Shutdown( qboolean destroyWindow, qboolean restarting ) {
	vk_debug("RE_Shutdown( %i, %i )\n", destroyWindow, restarting);
	if ( tr.world ) {
		R_FreeDfwWorldData( *tr.world );
		tr.world = nullptr;
	}
	vk_set_pipeline_defer( qfalse );
	RE_ClearDecals();
	RE_ClearWaterRipples();

	// The engine calls this on its way out of Com_Error, and one of the errors
	// it can be carrying is "this machine has no Vulkan driver" - raised from
	// inside vk_initialize, before there is an instance. Everything below wants
	// a device; without one it walks null function pointers and turns a message
	// the user could act on into a crash they cannot.
	if ( vk.instance == VK_NULL_HANDLE ) {
		for ( size_t i = 0; i < numCommands; i++ )
			Cmd_RemoveCommand( commands[i].cmd );

		if ( tr.inited ) {
			R_ImagePipeCancel();
			R_ShutdownWorldEffects();
			R_ShutdownFonts();
			R_ResetColorLutCache();
			vk_delete_textures();
			if ( destroyWindow && !restarting ) {
				WIN_VK_DestroyWindow();
				Com_Memset( &glConfig, 0, sizeof( glConfig ) );
			}
		}

		// The crash handler stays installed here too - see vk_crash.cpp. This is
		// the path taken when there is no Vulkan driver at all, and a machine
		// that cannot start the renderer is exactly the machine whose next fault
		// is worth a report.
		Com_Memset( &tr, 0, sizeof( tr ) );
		Com_Memset( &backEnd, 0, sizeof( backEnd ) );
		Com_Memset( &tess, 0, sizeof( tess ) );
		tr.registered = qfalse;
		tr.inited = qfalse;
		return;
	}

	for (size_t i = 0; i < numCommands; i++)
		Cmd_RemoveCommand(commands[i].cmd);

	// Drain or cancel any deferred image decodes BEFORE waiting idle or
	// destroying textures / resetting the descriptor pool (FND-75).
	// When keeping file-backed images across a map change, drain and flush
	// them so surviving image_t handles have valid pixels and layouts; when
	// destroying textures, cancel without touching image_t or Vulkan.
	if ( destroyWindow || !r_keepImages->integer ) {
		R_ImagePipeCancel();
	} else {
		R_ImagePipeDrain();
		if ( vk.useUploadQueue ) {
			vk_flush_staging_buffer( qfalse );
		}
	}

	R_ShutdownWorldEffects();
	R_ShutdownFonts();

	// Before the hunk goes, because the hunk is where the bookkeeping lives and
	// the device is where the buffers live. tr.vbos[] and tr.ibos[] are
#ifdef USE_VBO
	vk_wait_idle();
	vk_release_model_vbo();
#endif

	// The wipe holds pointers to images and pipelines, both of which are about
	// to stop existing.
	R_DissolveShutdown();

	// contains vulkan resources/state, reinitialized on a map change.
	//if (tr.registered) {

		// Note (FND-27): renderer is statically linked, so TheGhoul2InfoArray()
		// stays alive across vid_restart without PD_Store/PD_Load persistence.

		// THE MAP CHANGE KEEPS ITS PICTURES - LOAD-07.
		R_ResetColorLutCache();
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
		vk_shutdown( restarting ? VK_SHUTDOWN_RESTART : VK_SHUTDOWN_QUIT );
		Com_Memset(&glState, 0, sizeof(glState));

		if (destroyWindow && !restarting) {
			R_DfoShutdown();
			WIN_VK_DestroyWindow();
			Com_Memset(&glConfig, 0, sizeof(glConfig));
		}
	}

	tr.registered = qfalse;
	tr.inited = qfalse;
}

static void RE_PurgeGameAssets( void )
{
	R_ResetColorLutCache();
	if ( ( !r_nullGpu || !r_nullGpu->integer ) && vk.device != VK_NULL_HANDLE ) {
		R_ImagePipeCancel();
		vk_wait_idle();
		vk_delete_textures();
	}
	if ( CModelCache ) {
		CModelCache->DeleteAll();
	}
	R_DfoClearForHunk();
	RE_ClearDecals();
	RE_ClearWaterRipples();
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

	// SHD-17: Compile all deferred world/cgame/FX pipelines in parallel on df3Jobs.
	vk_prewarm_pipelines();

	vk_wait_idle();

	// WHAT THE ONE-SHOT COMMAND BUFFERS COST THIS LOAD - RG-08's evidence.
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
		vk_one_shot_worst_where = nullptr;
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

static void RE_GetGlconfig( glconfig_t *config ) {
	if ( config ) {
		*config = glConfig;
	}
}

extern void R_SVModelInit( void ); //tr_model.cpp

extern qhandle_t RE_RegisterServerSkin( const char *name );

// How many distinct levels have been loaded this run.
static int	s_currentLevel = 0;

void C_LevelLoadBegin(const char *psMapName, ForceReload_e eForceReload)
{
	static char sPrevMapName[MAX_QPATH]={0};
	bool bDeleteModels = eForceReload == eForceReload_MODELS || eForceReload == eForceReload_ALL;

	if( bDeleteModels )
		CModelCache->DeleteAll();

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


// The weather system. Single-player reaches it through the export table; the
// renderer's own header declares only part of it.
extern bool		R_GetWindGusting( vec3_t atPoint );
extern bool		R_IsOutside( vec3_t pos );
extern float	R_IsOutsideCausingPain( vec3_t pos );
extern bool		R_IsShaking( vec3_t pos );

#include "tr_exports.h"

/*
@@@@@@@@@@@@@@@@@@@@@
GetRefAPI

@@@@@@@@@@@@@@@@@@@@@
*/
extern "C" {
static void RE_GetFrameTelemetry( df3FrameTelemetry_t *out ) {
	if ( !out ) {
		return;
	}
	memset( out, 0, sizeof( *out ) );

	backEndCounters_t lastPc;
	R_GetLastBackEndCounters( &lastPc );

	out->exposure      = vk.tonemap.exposure_known ? vk.tonemap.exposure : 1.0f;
	out->exposureKnown = vk.tonemap.exposure_known;
	out->drawShaders   = lastPc.c_shaders;
	out->drawSurfaces  = lastPc.c_surfaces;
	out->drawVertices  = lastPc.c_vertexes;
	out->drawTriangles = lastPc.c_indexes / 3;
	out->debugViewMode = r_debugView ? r_debugView->integer : 0;
	Q_strncpyz( out->debugViewName, R_DebugViewName( out->debugViewMode ), sizeof( out->debugViewName ) );
	out->frameCount    = static_cast<uint32_t>( tr.frameCount > 0 ? tr.frameCount : 0 );
#ifdef VK_CUBEMAP
	out->iblActive     = ( vk.cubemapActive && tr.numCubemaps > 0 ) ? qtrue : qfalse;
#else
	out->iblActive     = qfalse;
#endif
	if ( vk.active && vk.device != VK_NULL_HANDLE ) {
		VkDeviceSize usage = 0, budget = 0, alloc = 0;
		vk_get_vram_budget( &usage, &budget, &alloc );
		out->vramUsageBytes  = static_cast<uint64_t>( usage );
		out->vramBudgetBytes = static_cast<uint64_t>( budget );
	}
}

Q_EXPORT refexport_t* QDECL GetRefAPI( int apiVersion ) {
	static refexport_t re;

	memset( &re, 0, sizeof( re ) );

	if ( apiVersion != REF_API_VERSION ) {
		vk_debug("Mismatched REF_API_VERSION: expected %i, got %i\n", REF_API_VERSION, apiVersion );
		return nullptr;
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
	re.PurgeGameAssets                        = RE_PurgeGameAssets;
	re.ReloadImageByPath                      = RE_ReloadImageByPath;
	re.ReloadMaterialByPath                   = RE_ReloadMaterialByPath;
	re.ReloadModelByPath                      = RE_ReloadModelByPath;
	re.ReloadDflLighting                      = RE_ReloadDflLighting;
	re.ReloadShaderPak                        = RE_ReloadShaderPak;
	re.ReloadShaderSpvBatch                   = RE_ReloadShaderSpvBatch;
	re.ReloadColorLuts                        = RE_ReloadColorLuts;

	// All data that will be used in a level should be
	// registered before rendering any frames to prevent disk hits,
	re.BeginRegistration                      = RE_BeginRegistration;
	re.GetGlconfig                            = RE_GetGlconfig;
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
	re.RegisterMedia_LevelLoadBegin           = RE_RegisterMedia_LevelLoadBegin;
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
	re.AddPolyToScene                         = RE_AddSinglePolyToScene;
	re.AddLightToScene                        = RE_AddLightToScene;
	re.AddCookieLightToScene                  = RE_AddCookieLightToScene;
	re.AddDfoEntityScorch                     = RE_AddDfoEntityScorch;
	re.ClearDfoEntityScorches                 = RE_ClearDfoEntityScorches;
	re.RenderScene                            = RE_RenderScene;
	re.GetLighting                            = RE_GetLighting;

	re.SetColor                               = RE_SetColor;
	re.DrawStretchPic                         = RE_StretchPic;
	re.DrawRotatePic                          = RE_RotatePic;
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
	re.GetFrameTelemetry                      = RE_GetFrameTelemetry;

	re.ProcessDissolve                        = RE_ProcessDissolve;
	re.DrawBackdropBlur                       = RE_DrawBackdropBlur;
	re.InitDissolve                           = RE_InitDissolve;


	//misc stuff
	re.MarkFragments                          = R_MarkFragments;
	re.AddDecal                               = RE_AddDecal;
	re.ClearDecals                            = RE_ClearDecals;
	re.AddWaterRipple                         = RE_AddWaterRipple;
	re.AddFxInstances                         = RE_AddFxInstances;

	//model stuff
	re.LerpTag                                = RE_LerpTagVoid;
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
	re.Compile2DGeometry                      = RE_Compile2DGeometry;
	re.DrawCompiled2DGeometry                 = RE_DrawCompiled2DGeometry;
	re.Release2DGeometry                      = RE_Release2DGeometry;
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
	re.R_inPVS                                = RE_inPVS;

	re.SVModelInit                            = R_SVModelInit;

	// Weather effects
	re.GetWindVector                          = RE_GetWindVector;
	re.GetWindGusting                         = RE_GetWindGusting;
	re.IsOutside                              = R_IsOutside;
	re.IsOutsideCausingPain                   = R_IsOutsideCausingPain;
	re.IsShaking                              = RE_IsShaking;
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
	re.G2API_DetachG2Model                    = G2API_DetachG2Model;
	re.G2API_GetAnimFileNameIndex             = G2API_GetAnimFileNameIndex;
	re.G2API_GetAnimFileInternalNameIndex     = G2API_GetAnimFileInternalNameIndex;
	re.G2API_GetAnimIndex                     = G2API_GetAnimIndex;
	re.G2API_GetAnimRangeIndex                = G2API_GetAnimRangeIndex;
	re.G2API_GetBoneAnim                      = G2API_GetBoneAnim;
	re.G2API_GetBoneAnimIndex                 = G2API_GetBoneAnimIndex;
	re.G2API_GetBoneIndex                     = G2API_GetBoneIndex;
	re.G2API_GetBoltMatrix                    = G2API_GetBoltMatrix;
	re.G2API_GetGLAName                       = G2API_GetGLAName;
	re.G2API_GetSurfaceName                   = G2API_GetSurfaceName;
	re.G2API_GetSurfaceRenderStatus           = G2API_GetSurfaceRenderStatus;
	re.G2API_GetTime                          = G2API_GetTime;
	re.G2API_GiveMeVectorFromMatrix           = G2API_GiveMeVectorFromMatrix;
	re.G2API_HaveWeGhoul2Models               = G2API_HaveWeGhoul2Models;
	re.G2API_IKMove                           = G2API_IKMove;
	re.G2API_InitGhoul2Model                  = G2API_InitGhoul2Model;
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
	re.G2API_RemoveGhoul2Model                = G2API_RemoveGhoul2Model;
	re.G2API_RemoveSurface                    = G2API_RemoveSurface;
	re.G2API_SaveGhoul2Models                 = G2API_SaveGhoul2Models;
	re.G2API_SetAnimIndex                     = G2API_SetAnimIndex;
	re.G2API_SetBoneAnim                      = G2API_SetBoneAnim;
	re.G2API_SetBoneAnimIndex                 = G2API_SetBoneAnimIndex;
	re.G2API_SetBoneAngles                    = G2API_SetBoneAngles;
	re.G2API_SetBoneAnglesIndex               = G2API_SetBoneAnglesIndex;
	re.G2API_SetBoneIKState                   = G2API_SetBoneIKState;
	re.G2API_SetGhoul2ModelIndexes            = G2API_SetGhoul2ModelIndexes;
	re.G2API_SetLodBias                       = G2API_SetLodBias;
	re.G2API_SetNewOrigin                     = G2API_SetNewOrigin;
	re.G2API_SetRagDoll                       = G2API_SetRagDoll;
	re.DFO_RagdollGetPose                     = DFO_RagdollGetPose;
	re.DFO_RagdollApplyPose                   = DFO_RagdollApplyPose;
	re.DFO_RagdollClear                       = DFO_RagdollClear;
	re.G2API_SetFacialState                   = G2API_SetFacialState;
	re.G2API_SetRootSurface                   = G2API_SetRootSurface;
	re.G2API_SetSkin                          = G2API_SetSkin;
	re.G2API_SetSurfaceOnOff                  = G2API_SetSurfaceOnOff;
	re.G2API_SetTime                          = G2API_SetTime;
	re.G2API_StopBoneAnim                     = G2API_StopBoneAnim;
	re.G2API_StopBoneAnimIndex                = G2API_StopBoneAnimIndex;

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
