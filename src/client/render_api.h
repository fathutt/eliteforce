/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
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

#pragma once

#include "core/render_types.h"
#include "core/qcommon.h"
#include "platform/sys/sys_public.h"		// window_t, windowDesc_t, VkInstance

#define	REF_API_VERSION		21

// refimport_t stood here: about a hundred function pointers the client filled
// in and handed to the renderer at load time, because the renderer was a
// separate module and had no other way to reach the engine. There is one
// binary now. The renderer calls the engine directly, and what it may call is
// declared in src/render/vulkan/tr_engine_api.h - where the compiler checks the
// signatures, the calls can be inlined, and a backtrace has function names in
// it instead of pointers.



//
// these are the functions exported by the refresh module
//
typedef struct {
	// called before the library is unloaded
	// if the system is just reconfiguring, pass destroyWindow = qfalse,
	// which will keep the screen from flashing to the desktop.
	void	(*Shutdown)( qboolean destroyWindow, qboolean restarting );
	// Drop cached game assets (file-backed textures, model disk cache, anim CFGs)
	// without tearing down the SDL window or Vulkan device (UI-20 game switch).
	void	(*PurgeGameAssets)( void );

	// Dev hot reload contours (ENG-14), called strictly on main thread outside frame.
	qboolean (*ReloadImageByPath)( const char *vfsPath );
	qboolean (*ReloadMaterialByPath)( const char *vfsPath );
	qboolean (*ReloadModelByPath)( const char *vfsPath );
	// Returns 1 = reloaded in-place, 0 = ignored/failed (last-known-good kept),
	// -1 = structural change (page count or hasDeluxe changed; caller should reload map).
	int      (*ReloadDflLighting)( const char *vfsPath );
	qboolean (*ReloadShaderPak)( void );
	// SHD-18: hot-reload one or more loose .spv files by OS or VFS path; returns count swapped.
	int      (*ReloadShaderSpvBatch)( const char *const *paths, int count );
	// ENG-55: hot-reload cached 3D .cube color grading LUTs in-place.
	int      (*ReloadColorLuts)( void );

	// All data that will be used in a level should be
	// registered before rendering any frames to prevent disk hits,
	void	(*BeginRegistration)( glconfig_t *config );
	void	(*GetGlconfig)( glconfig_t *config );
	qhandle_t (*RegisterModel)( const char *name );
	qhandle_t (*RegisterSkin)( const char *name );
	qhandle_t (*RegisterShader)( const char *name );
	qhandle_t (*RegisterShaderNoMip)( const char *name );
	// The texel size of the image a shader draws with, for a caller that has to
	// place something inside it - a sprite sheet, where the interface says "the
	// icon is the square at 64,0" and needs the sheet's size to turn that into
	// texture coordinates. qfalse if the shader has no image.
	qboolean  (*GetShaderImageSize)( qhandle_t hShader, int *width, int *height );
	void	(*LoadWorld)( const char *name );
	void	(*R_LoadImage)( const char *name, byte **pic, int *width, int *height );

	// these two functions added to help with the new model alloc scheme...
	//
	void	(*RegisterMedia_LevelLoadBegin)(const char *psMapName, ForceReload_e eForceReload, qboolean bAllowScreenDissolve);
	void	(*RegisterMedia_LevelLoadEnd)(void);
	int		(*RegisterMedia_GetLevel)(void);
	qboolean	(*RegisterModels_LevelLoadEnd)(qboolean bDeleteEverythingNotUsedThisLevel );
	qboolean	(*RegisterImages_LevelLoadEnd)(void);

	// the vis data is a large enough block of data that we go to the trouble
	// of sharing it with the clipmodel subsystem
	void	(*SetWorldVisData)( const byte *vis );

	// EndRegistration will draw a tiny polygon with each texture, forcing
	// them to be loaded into card memory
	void	(*EndRegistration)( void );

	// a scene is built up by calls to R_ClearScene and the various R_Add functions.
	// Nothing is drawn until R_RenderScene is called.
	void	(*ClearScene)( void );
	void	(*AddRefEntityToScene)( const refEntity_t *re );
	void	(*AddPolyToScene)( qhandle_t hShader , int numVerts, const polyVert_t *verts );
	void	(*AddDecal)( const refDecal_t *decal );
	void	(*ClearDecals)( void );
	void	(*AddWaterRipple)( const vec3_t origin );
	void	(*AddFxInstances)( qhandle_t hShader, const refFxInstance_t *instances, int count, int flags );
	void	(*AddLightToScene)( const vec3_t org, float intensity, float r, float g, float b );
	void	(*AddCookieLightToScene)( const refCookieLight_t *light );
	void	(*AddDfoEntityScorch)( const refDfoScorch_t *scorch );
	void	(*ClearDfoEntityScorches)( int entityKey );
	void	(*ExtinguishScreenLightAt)( const vec3_t origin, float radius );
	void	(*RenderScene)( const refdef_t *fd );
	qboolean(*GetLighting)( const vec3_t org, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir);

	void	(*SetColor)( const float *rgba );	// NULL = 1,1,1,1
	void	(*DrawStretchPic) ( float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, qhandle_t hShader );	// 0 = white
	void	(*DrawRotatePic) ( float x, float y, float w, float h,
		float s1, float t1, float s2, float t2, float a1, qhandle_t hShader );	// 0 = white
	// An arbitrary two-dimensional mesh, in the virtual screen's coordinates.
	void	(*Draw2DGeometry)( const r2dVertex_t *verts, int numVerts,
				const unsigned short *indexes, int numIndexes,
				qhandle_t hShader, float offsetX, float offsetY );

	// Persistent GPU VBO/IBO path for compiled UI meshes (REF-03).
	qhandle_t (*Compile2DGeometry)( const r2dVertex_t *verts, int numVerts,
				const unsigned short *indexes, int numIndexes );
	void	(*DrawCompiled2DGeometry)( qhandle_t geom, qhandle_t hShader,
				float offsetX, float offsetY, const float *transform4x4 );
	void	(*Release2DGeometry)( qhandle_t geom );

	// A texture out of raw RGBA, kept until the renderer goes away. Returns a
	// shader handle, because that is what everything else in this interface
	// takes.
	qhandle_t (*CreateRawImage)( const char *name, const byte *rgba, int width, int height );
	qboolean (*UpdateRawImage)( qhandle_t hShader, const byte *rgba, int width, int height );

	void	(*LAGoggles)(void);
	void	(*Scissor) ( float x, float y, float w, float h);	// 0 = white

	// Which rectangle of the window the 640x480 virtual screen maps onto:
	// 0 for a picture fitted and centred with margins, 1 for the head-up
	// display's space, which is the shape of the window and as wide as
	// glconfig_t::virtualWidth says. See space2D_t in the renderer.
	void	(*Set2DSpace) ( int space, float offsetX );

	// How big that head-up display space IS, in its own units.
	void	(*Get2DSpace) ( float *width, float *height );

	// Draw images for cinematic rendering, pass as 32 bit rgba
	void	(*DrawStretchRaw) (int x, int y, int w, int h, int cols, int rows, const byte *data, int client, qboolean dirty);
	void	(*UploadCinematic) (int cols, int rows, const byte *data, int client, qboolean dirty);

	void	(*BeginFrame)( stereoFrame_t stereoFrame );

	// if the pointers are not NULL, timing info will be returned
	void	(*EndFrame)( int *frontEndMsec, int *backEndMsec );
	void	(*GetFrameTelemetry)( df3FrameTelemetry_t *out );

	qboolean (*ProcessDissolve)(void);
	qboolean (*InitDissolve)(qboolean bForceCircularExtroWipe);
	void	(*DrawBackdropBlur)( qboolean capture, float strength );


	//misc stuff
	int		(*MarkFragments)( int numPoints, const vec3_t *points, const vec3_t projection,
				   int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer );

	//model stuff
	void	(*LerpTag)( orientation_t *tag,  qhandle_t model, int startFrame, int endFrame,
					 float frac, const char *tagName );
	void	(*ModelBounds)( qhandle_t model, vec3_t mins, vec3_t maxs );

	void	(*GetLightStyle)(int style, color4ub_t color);
	void	(*SetLightStyle)(int style, int color);

	void	(*GetBModelVerts)( int bmodelIndex, vec3_t *vec, vec3_t normal );
	void	(*WorldEffectCommand)(const char *command);
	void	(*GetModelBounds)(refEntity_t *refEnt, vec3_t bounds1, vec3_t bounds2);

	int		(*RegisterFont)(const char *name);

	int		(*Font_HeightPixels)(const int index, const float scale);
	int		(*Font_StrLenPixels)(const char *s, const int index, const float scale);
	void	(*Font_DrawString)(int x, int y, const char *s, const float *rgba, const int iFontHandle, int iMaxPixelWidth, const float scale);
	int		(*Font_StrLenChars) (const char *s);

	// The two a caller needs when it is building geometry rather than asking for
	// a picture.
	void	(*Font_Metrics)( int index, float scale, fontMetrics_t *metrics );
	int		(*Font_GlyphQuads)( int index, float scale, const char *utf8,
				fontGlyphQuad_t *out, int maxOut, qhandle_t *atlas );

	qboolean (*Language_IsAsian) (void);
	qboolean (*Language_UsesSpaces) (void);
	unsigned int (*AnyLanguage_ReadCharFromString)( char *psText, int * piAdvanceCount, qboolean *pbIsTrailingPunctuation /* = NULL */);
	unsigned int (*AnyLanguage_ReadCharFromString2)( char **psText, qboolean *pbIsTrailingPunctuation /* = NULL */);

	// Misc
	void	(*R_InitWorldEffects)(void);
	// Called by Hunk_Clear, once before it frees and once after. The first is
	// for releasing what the hunk only describes - device objects whose
	// bookkeeping is hunk-allocated - and the second for dropping the
	// pointers. See the note above RE_HunkClear in tr_init.cpp.
	void	(*RE_HunkClearBegin)(void);
	void	(*RE_HunkClear)(void);
	qboolean (*R_inPVS)(vec3_t p1, vec3_t p2);

	void	(*SVModelInit)(void);

	// Weather effects
	bool	(*GetWindVector)( vec3_t windVector, vec3_t atPoint );
	bool	(*GetWindGusting)( vec3_t atpoint );
	bool	(*IsOutside)( vec3_t pos );
	float	(*IsOutsideCausingPain)( vec3_t pos );
	bool	(*IsShaking)( vec3_t pos );
	void	(*AddWeatherZone)( vec3_t mins, vec3_t maxs );
	bool	(*SetTempGlobalFogColor)( vec3_t color );

	void	(*SetRangedFog)(float dist);
} refexport_t;

// this is the only function actually exported at the linker level
// If the module can't init to a valid rendering state, NULL will be
// returned.

using GetRefAPI_t = refexport_t *(*)(int);
