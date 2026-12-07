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

#ifndef TR_LOCAL_H
#define TR_LOCAL_H

#define HDR_DELUXE_LIGHTMAP

#define USE_VK_PBR
#ifdef USE_VK_PBR
	#define VK_DLIGHT_GPU		// 
	#define VK_PBR_BRDFLUT		// for inspecting codebase, does not toggle brdflut. 
	#define VK_CUBEMAP	

	#ifdef VK_CUBEMAP
		#define REF_CUBEMAP_IRRADIANCE_SIZE 64
		#define REF_CUBEMAP_SIZE			256
	#endif
#endif

#define USE_VBO					// store static world geometry in VBO
#ifdef USE_VBO
	#define MAX_VBOS      4096

	#define USE_VBO_GHOUL2
	#define USE_VBO_MDV	
	#define USE_VBO_SS
	#define USE_VBO_GRID		/* put SF_GRID to VBO */
#endif


#define USE_FOG_ONLY
#define USE_FOG_COLLAPSE		// not compatible with legacy dlights
#if defined ( USE_VBO ) && !defined( USE_FOG_ONLY )
#define USE_FOG_ONLY
#endif

#define USE_PMLIGHT				// promode dynamic lights via \r_dlightMode 1|2
#define MAX_REAL_DLIGHTS		( MAX_DLIGHTS*2 )
#define MAX_LITSURFS			( MAX_DRAWSURFS )
#define	MAX_FLARES				256
	
// The widest texture the renderer will keep, before the hardware's own limit is
// applied on top of it. This was 2048, and the number came from two places that
// had both stopped being true:
//
//   ResampleTexture kept its two column tables as fixed arrays of 2048 on the
//   stack, so anything wider could not be indexed. They are scratch-allocated
//   now;
//
//   maxTextureSize was additionally clamped so that one image fitted inside
//   IMAGE_CHUNK_SIZE, the unit of the renderer's own image memory allocator.
//   That allocator no longer exists - images go through VMA - and the constant
//   was governing nothing but this.
//
// What is left is arithmetic. ResampleTexture computes inwidth * 0x10000 in an
// integer to get a 16.16 step, so the width has to stay below 32768; the next
// power of two down is the ceiling, and hardware reporting less than that wins
// anyway (see vk_init.cpp).
#define MAX_TEXTURE_SIZE		16384
#define MAX_TEXTURE_UNITS		8

#define USE_BUFFER_CLEAR		/* clear attachments on render pass begin */

// q_shared.h first, and explicitly. Multiplayer's qfiles.h includes it itself;
// single-player's includes nothing and expects to be second, so this exact
// ordering is what rd-vanilla/tr_local.h does. Getting it wrong is worth
// eleven thousand errors, all of them "vec3_t does not name a type".
#include "core/q_shared.h"
#include "core/qfiles.h"
#include "asset/dfm.h"
#include "render/common/tr_public.h"
#include "tr_common.h"
// After tr_types.h has been pulled in, because every entry tests what that
// header did or did not define. Temporary; see the file for its lifetime.
// After the shim, because it is guarded on what the shim decided.
#include "tr_mem.h"
#include "tr_engine.h"
// LOAD-15: df3FileLoc_t, which both sides of the engine interface name.
// tr_engine_api.h deliberately includes nothing, so it comes in ahead of it.
#include "../../core/file_loc.h"
#include "tr_engine_api.h"
// No ghoul2_shared.h include here. Multiplayer keeps it in codemp/ghoul2 and
// includes it explicitly; single-player keeps it in code/game and q_shared.h
// pulls it in itself, guarded by GHOUL2_SHARED_H_INC. Including it directly
// ahead of that context is worth 11000 errors, because the file is not
// self-contained: it names types q_shared.h has not defined yet.

#include "tr_allocator.h"


#if defined(_WIN32)
#	include <windows.h>
#endif

// I know...
#define	MAX_UINT			((unsigned)(~0))
typedef enum {
	CT_FRONT_SIDED,
	CT_BACK_SIDED,
	CT_TWO_SIDED
} cullType_t;

// Vulkan
#include "vk_local.h"

// GL constants substitutions
typedef enum {
	GL_NEAREST = 105,
	GL_LINEAR,
	GL_NEAREST_MIPMAP_NEAREST,
	GL_LINEAR_MIPMAP_NEAREST,
	GL_NEAREST_MIPMAP_LINEAR,
	GL_LINEAR_MIPMAP_LINEAR,
	GL_MODULATE,
	GL_ADD,
	GL_ADD_NONIDENTITY,

	GL_BLEND_MODULATE,
	GL_BLEND_ADD,
	GL_BLEND_ALPHA,
	GL_BLEND_ONE_MINUS_ALPHA,
	GL_BLEND_MIX_ALPHA,				// SRC_ALPHA + ONE_MINUS_SRC_ALPHA
	GL_BLEND_MIX_ONE_MINUS_ALPHA,	// ONE_MINUS_SRC_ALPHA + SRC_ALPHA

	GL_BLEND_DST_COLOR_SRC_ALPHA, // GLS_SRCBLEND_DST_COLOR + GLS_DSTBLEND_SRC_ALPHA

	GL_DECAL,
	GL_BACK_LEFT,
	GL_BACK_RIGHT
} glCompat;

//#define GL_INDEX_TYPE						GL_UNSIGNED_INT
#define GL_INDEX_TYPE						uint32_t
#define GLint								int
#define GLuint								unsigned int
#define GLboolean							VkBool32

#define GL_POINTS							0x0000
#define GL_LINES							0x0001
#define GL_TRIANGLES						0x0004
#define GL_QUADS							0x0007
#define GL_POLYGON							0x0009

#define GL_RGB5								0x8050
#define GL_RGB8								0x8051
#define GL_RGBA4							0x8056
#define GL_RGBA8							0x8058

#define GL_CLAMP_TO_EDGE					0x812F
#define GL_RGB4_S3TC						0x83A1
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT		0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT	0x83F3

typedef void GLvoid;
typedef int GLsizei;
typedef unsigned int glIndex_t;

#define LL(x) x=LittleLong(x)

// 14 bits
// can't be increased without changing bit packing for drawsurfs
// see QSORT_SHADERNUM_SHIFT
#define SHADERNUM_BITS	14
#define MAX_SHADERS		(1<<SHADERNUM_BITS)
#define SHADERNUM_MASK	(MAX_SHADERS-1)

//#define MAX_SHADER_STATES 2048
#define MAX_STATES_PER_SHADER 32
#define MAX_STATE_NAME 32

typedef enum
{
	DLIGHT_VERTICAL	= 0,
	DLIGHT_PROJECTED
} eDLightTypes;

typedef struct dlight_s {
	eDLightTypes	mType;

	vec3_t			origin;
	vec3_t			origin2;
	vec3_t			mProjOrigin;		// projected light's origin

	vec3_t			color;				// range from 0.0 to 1.0, should be color normalized

	float			radius;
	float			mProjRadius;		// desired radius of light

	int				additive;			// texture detail is lost tho when the lightmap is dark
	qboolean		linear;
#ifdef USE_PMLIGHT
	struct litSurf_s* head;
	struct litSurf_s* tail;

	// What can CAST into this light, which is not the same set as what the
	// light lights. A caster does not have to be in the camera's frustum and
	// does not have to have a lighting stage - a blank wall blocks light - so
	// this is its own list rather than a filter over the one above. Both are
	// allocated out of the same pool.
	struct litSurf_s* shadowHead;
	struct litSurf_s* shadowTail;

	// WHICH PART OF THE ATLAS THIS LIGHT'S CUBE IS IN, or -1 for a light that
	// did not get one.
	//
	// The atlas used to hold one light and be refilled for the next, so there
	// was nothing to say: whatever was in it belonged to whichever light was
	// being drawn. It holds r_shadowMapLights of them now, filled once for the
	// whole frame, so every light has to carry its own answer - and a light
	// without a slot is not an error, it is the ordinary case for the fifth
	// lamp in a room.
	int				shadowSlot;
#endif

	vec3_t			transformed;		// origin in local coordinate system
	vec3_t			transformed2;		// origin2 in local coordinate system
	vec3_t			mProjTransformed;	// projected light's origin in local coordinate system

	vec3_t			mDirection;
	vec3_t			mBasis2;
	vec3_t			mBasis3;

	vec3_t			mTransDirection;
	vec3_t			mTransBasis2;
	vec3_t			mTransBasis3;
} dlight_t;


// a trRefEntity_t has all the information passed in by
// the client game, as well as some locally derived info
typedef struct trRefEntity_s {
	refEntity_t	e;

	float		axisLength;		// compensate for non-normalized axis
	qboolean	lightingCalculated;
	vec3_t		lightDir;			// normalized direction towards light, original
	vec3_t		modelLightDir;  // normalized direction towards light, in model space
	vec3_t		ambientLight;	// color normalized to 0-255
	int			ambientLightInt;	// 32 bit rgba packed
	vec3_t		directedLight;

#ifdef USE_PMLIGHT
#endif
	qboolean	intShaderTime;
} trRefEntity_t;


typedef struct orientationr_s {
	vec3_t		origin;			// in world coordinates
	matrix3_t	axis;		// orientation in world
	vec3_t		viewOrigin;		// viewParms->or.origin in local coordinates
	float		modelViewMatrix[16];
	float		modelMatrix[16];
} orientationr_t;

typedef struct textureMode_s {
	const char *name;
	int	minimize, maximize;
} textureMode_t;

extern	int	gl_filter_min, gl_filter_max;

typedef enum
{
	IMGFLAG_NONE			= 0x0000,
	IMGFLAG_MIPMAP			= 0x0001,
	IMGFLAG_PICMIP			= 0x0002,
	IMGFLAG_CUBEMAP			= 0x0004,
	IMGFLAG_CLAMPTOEDGE		= 0x0008,
	IMGFLAG_CLAMPTOBORDER	= 0x0010,
	IMGFLAG_NO_COMPRESSION	= 0x0020,
	IMGFLAG_NOLIGHTSCALE	= 0x0040,
	IMGFLAG_LIGHTMAP		= 0x0080,
	IMGFLAG_NOSCALE			= 0x0100,
	IMGFLAG_RGB				= 0x0200,
	IMGFLAG_COLORSHIFT		= 0x0400,
	IMGFLAG_STORAGE			= 0x0800,

	// THIS IMAGE HOLDS DATA, NOT COLOUR, so it must not be decoded from sRGB.
	//
	// Colour art is authored on a display and stored sRGB-encoded; a normal
	// map, a roughness-metalness-occlusion pack, a mask or a lookup table is a
	// set of numbers that happen to be stored in a texture. Decoding those
	// through a transfer function bends the numbers. Everything else gets the
	// _SRGB format so the hardware decodes it for free on every fetch, which is
	// what puts the lighting maths in a linear space at all.
	IMGFLAG_LINEAR			= 0x1000,
} imgFlags_t;

#if defined( _WIN32 )
DEFINE_ENUM_FLAG_OPERATORS( imgFlags_t );
#elif defined( __linux__ ) || defined( __APPLE__ ) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
inline constexpr imgFlags_t operator | (imgFlags_t a, imgFlags_t b) throw() {
	return imgFlags_t(((int)a) | ((int)b));
}
inline imgFlags_t &operator |= (imgFlags_t &a, imgFlags_t b) throw() {
	return (imgFlags_t &)(((int&)a) |= ((int)b));
}
inline constexpr imgFlags_t operator & (imgFlags_t a, imgFlags_t b) throw() {
	return imgFlags_t(((int)a) & ((int)b));
}
inline imgFlags_t &operator &= (imgFlags_t &a, imgFlags_t b) throw() {
	return (imgFlags_t &)(((int &)a) &= ((int)b));
}
inline constexpr imgFlags_t operator ~ (imgFlags_t a) throw() {
	return imgFlags_t(~((int)a));
}
#endif

typedef struct image_s {
	char					*imgName;					// game path, including extension
	struct image_s			*next;
	word					width, height;				// after power of two and picmip but not including clamp to MAX_TEXTURE_SIZE
	uint32_t				uploadWidth, uploadHeight;	// after power of two and picmip but not including clamp to MAX_TEXTURE_SIZE
	uint32_t				index;
	imgFlags_t				flags;

	int						frameUsed;					// for texture usage in frame statistics

	// Which map load last asked for this picture - LOAD-07. A map change keeps
	// what came from a file, and this is how it decides what to let go of when
	// the total is over budget: an image the map that just ended never touched.
	int						lastMapUsed;
	int						internalFormat;

	bool					mipmap;						// deprecated
	bool					allowPicmip;				// deprecated

	uint32_t				type;
	uint32_t				layers;
	// Zero or one for the ordinary two-dimensional case, which is every image
	// this renderer had until the light grid. Anything above one makes the
	// image a VK_IMAGE_TYPE_3D with a matching view, and the sampler reads it
	// with three coordinates and filters between slices - which is the whole
	// reason for it: a volume marched with point sampling looks like a stack of
	// cards.
	uint32_t				depth;
	VkImage					handle;
	VmaAllocation			allocation;
	VkImageView				view;
	VkDescriptorSet			descriptor_set;
	// The same sampler, view and layout that descriptor_set was written with,
	// kept because a pushed descriptor needs the contents rather than the set.
	// Filled by vk_update_descriptor_set, which is the one place that decides
	// which sampler an image gets.
	VkDescriptorImageInfo	descriptor_info;
	qboolean				isLightmap;
	uint32_t				mipLevels;		// gl texture binding
	VkSamplerAddressMode	wrapClampMode;	
} image_t;

typedef struct cubemap_s {
	char		name[MAX_QPATH];
	vec3_t		origin;
	float		parallaxRadius;
	image_t		*prefiltered_image;
	image_t		*irradiance_image;
} cubemap_t;

typedef struct VBO_s
{	
	int				index;

	VkBuffer		buffer;
	VmaAllocation	allocation;

	uint32_t		offsets[12];

	int				size;
	void			*mapped;
	struct {
		VkBuffer		buffer;
		VmaAllocation	allocation;
	} staging;
} VBO_t;

typedef struct IBO_s
{
	VkBuffer		buffer;
	VmaAllocation	allocation;

	int				size;
	void			*mapped;

	struct {
		VkBuffer		buffer;
		VmaAllocation	allocation;
	} staging;	
} IBO_t;

//===============================================================================

typedef enum {
	SS_BAD,
	SS_PORTAL,			// mirrors, portals, viewscreens
	SS_ENVIRONMENT,		// sky box
	SS_OPAQUE,			// opaque

	SS_DECAL,			// scorch marks, etc.
	SS_SEE_THROUGH,		// ladders, grates, grills that may have small blended edges
						// in addition to alpha test
	SS_BANNER,

	SS_INSIDE,			// inside body parts (i.e. heart)
	SS_MID_INSIDE,
	SS_MIDDLE,
	SS_MID_OUTSIDE,
	SS_OUTSIDE,			// outside body parts (i.e. ribs)

	SS_FOG,

	SS_UNDERWATER,		// for items that should be drawn in front of the water plane
						//
						// Also where the scene depth is resolved for soft
						// particles: everything above this line either writes
						// depth or is a decal on something that does, and
						// everything below it is transparent. See
						// SOFT_PARTICLE_INSERT_POINT.

	SS_BLEND0,			// regular transparency and filters
	SS_BLEND1,			// generally only used for additive type effects
	SS_BLEND2,
	SS_BLEND3,

	SS_BLEND6,
	SS_STENCIL_SHADOW,
	SS_ALMOST_NEAREST,	// gun smoke puffs

	SS_NEAREST			// blood blobs
} shaderSort_t;


#define MAX_SHADER_STAGES 8

typedef enum {
	GF_NONE,

	GF_SIN,
	GF_SQUARE,
	GF_TRIANGLE,
	GF_SAWTOOTH,
	GF_INVERSE_SAWTOOTH,

	GF_NOISE,
	GF_RAND

} genFunc_t;


typedef enum {
	DEFORM_NONE,
	DEFORM_WAVE,
	DEFORM_NORMALS,
	DEFORM_BULGE,
	DEFORM_BULGE_UNIFORM,
	DEFORM_MOVE,
	DEFORM_PROJECTION_SHADOW,
	DEFORM_AUTOSPRITE,
	DEFORM_AUTOSPRITE2,
	DEFORM_TEXT0,
	DEFORM_TEXT1,
	DEFORM_TEXT2,
	DEFORM_TEXT3,
	DEFORM_TEXT4,
	DEFORM_TEXT5,
	DEFORM_TEXT6,
	DEFORM_TEXT7,
	DEFORM_DISINTEGRATION
} deform_t;

typedef enum {
	AGEN_IDENTITY,
	AGEN_SKIP,
	AGEN_ENTITY,
	AGEN_ONE_MINUS_ENTITY,
	AGEN_VERTEX,
	AGEN_ONE_MINUS_VERTEX,
	AGEN_LIGHTING_SPECULAR,
	AGEN_WAVEFORM,
	AGEN_PORTAL,
	AGEN_BLEND,
	AGEN_CONST,
	AGEN_DOT,
	AGEN_ONE_MINUS_DOT
} alphaGen_t;

typedef enum {
	CGEN_BAD,
	CGEN_IDENTITY_LIGHTING,	// tr.identityLight
	CGEN_IDENTITY,			// always (1,1,1,1)
	CGEN_ENTITY,			// grabbed from entity's modulate field
	CGEN_ONE_MINUS_ENTITY,	// grabbed from 1 - entity.modulate
	CGEN_EXACT_VERTEX,		// tess.vertexColors
	CGEN_VERTEX,			// tess.vertexColors * tr.identityLight
	CGEN_ONE_MINUS_VERTEX,
	CGEN_WAVEFORM,			// programmatically generated
	CGEN_LIGHTING_DIFFUSE,
	CGEN_LIGHTING_DIFFUSE_ENTITY, //diffuse lighting * entity
	CGEN_FOG,				// standard fog
	CGEN_CONST,				// fixed color
	CGEN_LIGHTMAPSTYLE,
	CGEN_DISINTEGRATION_1,
	CGEN_DISINTEGRATION_2
} colorGen_t;

typedef enum {
	TCGEN_BAD,
	TCGEN_IDENTITY,			// clear to 0,0
	TCGEN_LIGHTMAP,
	TCGEN_LIGHTMAP1,
	TCGEN_LIGHTMAP2,
	TCGEN_LIGHTMAP3,
	TCGEN_TEXTURE,
	TCGEN_UV2,				// FMT-06 unique per-surface UV (TILE-01)
	TCGEN_ENVIRONMENT_MAPPED,
	TCGEN_FOG,
	TCGEN_VECTOR			// S and T from world coordinates
} texCoordGen_t;

typedef enum {
	ACFF_NONE,
	ACFF_MODULATE_RGB,
	ACFF_MODULATE_RGBA,
	ACFF_MODULATE_ALPHA
} acff_t;

typedef enum {
	GLFOGOVERRIDE_NONE = 0,
	GLFOGOVERRIDE_BLACK,
	GLFOGOVERRIDE_WHITE,

	GLFOGOVERRIDE_MAX
} EGLFogOverride;

typedef struct waveForm_s {
	genFunc_t	func;

	float base;
	float amplitude;
	float phase;
	float frequency;
} waveForm_t;

#define TR_MAX_TEXMODS 4

typedef enum {
	TMOD_NONE,
	TMOD_TRANSFORM,
	TMOD_TURBULENT,
	TMOD_SCROLL,
	TMOD_SCALE,
	TMOD_STRETCH,
	TMOD_ROTATE,
	TMOD_ENTITY_TRANSLATE
} texMod_t;

#define	MAX_SHADER_DEFORMS	3
typedef struct deformStage_s {
	deform_t	deformation;			// vertex coordinate modification type

	vec3_t		moveVector;
	waveForm_t	deformationWave;
	float		deformationSpread;

	float		bulgeWidth;
	float		bulgeHeight;
	float		bulgeSpeed;
} deformStage_t;


typedef struct texModInfo_s {
	texMod_t		type;

	// used for TMOD_TURBULENT and TMOD_STRETCH
	waveForm_t		wave;

	// used for TMOD_TRANSFORM
	float			matrix[2][2];		// s' = s * m[0][0] + t * m[1][0] + trans[0]
	float			translate[2];		// t' = s * m[0][1] + t * m[0][1] + trans[1]
} texModInfo_t;

// SSDEF_IS_SPRITE is set on every surface-sprite pipeline and means nothing to
// the shader. It exists because this word was doing two jobs and failing the
// second: it says WHICH VARIANT, and it was also being read as "is this a
// surface sprite at all" - by vk_pipeline_layout_for_def, which picks the
// pipeline layout from it.
//
// A plain vertical sprite - grass standing up, the commonest kind there is -
// sets NONE of the variant bits. So its pipeline was built against the ordinary
// layout while its draw item bound the sprite descriptor set, and the
// validation layer said so on a retail map, ten times a frame:
//
//   vkCmdDrawIndexedIndirect(): VkDescriptorSet 0xccb bound as set 1 is not
//   compatible with corresponding VkPipelineLayout 0x11
//
// Only sprites that happened to carry a variant bit - oriented, facing up,
// flattened, additive, fogged - were built correctly. The default one was not,
// which is the worst way round for a defect to be.
#define SSDEF_IS_SPRITE       0x100
#define SSDEF_FACE_CAMERA     0x01
#define SSDEF_ALPHA_TEST      0x02
#define SSDEF_FACE_UP         0x04
#define SSDEF_FX_SPRITE       0x08
#define SSDEF_USE_FOG         0x10
#define SSDEF_FOG_MODULATE    0x20
#define SSDEF_ADDITIVE        0x40
#define SSDEF_FLATTENED       0x80

#define SSDEF_ALL             0xFF   // the VARIANT bits only; SSDEF_IS_SPRITE is not one
#define SSDEF_COUNT           (SSDEF_ALL + 1)

typedef struct surfaceSprite_s
{
	int				type;
	float			width, height, density, wind, windIdle, fadeDist, fadeMax, fadeScale;
	float			fxAlphaStart, fxAlphaEnd, fxDuration, vertSkew;
	vec2_t			variance, fxGrow;
	int				facing;		// Hangdown on vertical sprites, faceup on others.
	uint32_t		ssbo_bits;
} surfaceSprite_t;

enum type_t
{
	SURFSPRITE_NONE,
	SURFSPRITE_VERTICAL,
	SURFSPRITE_ORIENTED,
	SURFSPRITE_EFFECT,
	SURFSPRITE_WEATHERFX,
	SURFSPRITE_FLATTENED,
};

enum surfaceSpriteOrientation_t
{
	SURFSPRITE_FACING_NORMAL,
	SURFSPRITE_FACING_UP,
	SURFSPRITE_FACING_DOWN,
	SURFSPRITE_FACING_ANY,
};

#define	MAX_IMAGE_ANIMATIONS	32

typedef struct textureBundle_s {
	image_t			*image[MAX_IMAGE_ANIMATIONS];

	texCoordGen_t	tcGen;
	vec3_t			*tcGenVectors;

	texModInfo_t	*texMods;
	short			numTexMods;
	short			numImageAnimations;
	float			imageAnimationSpeed;

	bool			oneShotAnimMap;				// check this
	bool			vertexLightmap;				// check this
	
	waveForm_t		rgbWave;
	colorGen_t		rgbGen;

	waveForm_t		alphaWave;
	alphaGen_t		alphaGen;

	byte			constantColor[4];			// for CGEN_CONST and AGEN_CONST
	acff_t			adjustColorsForFog;
	EGLFogOverride	mGLFogColorOverride;

	qboolean		isLightmap;
	qboolean		isVideoMap;
	unsigned int 	isScreenMap : 1;
	unsigned int 	dlight : 1;

	int				videoMapHandle;
	bool			glow;

#ifdef USE_VK_PBR
	// have no dedicated bundle indexes for pbr samplers
	image_t			*deluxeMap;
#endif
} textureBundle_t;


#define NUM_TEXTURE_BUNDLES 3

typedef struct shaderStage_s {
	bool			active;
	bool			isDetail;

	byte			index;						// index of stage
	byte			lightmapStyle[2];

	textureBundle_t	bundle[NUM_TEXTURE_BUNDLES];

	qboolean		depthFragment;

	uint32_t		stateBits;					// GLS_xxxx mask
	uint32_t		tessFlags;
	uint32_t		numTexBundles;

	int				mtEnv;						// 0, GL_MODULATE, GL_ADD, glCompat
	int				mtEnv3;						// 0, GL_MODULATE, GL_ADD, GL_DECAL

	surfaceSprite_t	*ss;

	// Whether this object emits a glow or not.
	bool			glow;


	uint32_t		vk_pipeline[2];
	uint32_t		vk_2d_pipeline;
	uint32_t		vk_portal_pipeline;
	uint32_t		vk_mirror_pipeline[2];
	uint32_t		vk_pipeline_df; // depthFragment
	uint32_t		vk_mirror_pipeline_df;
#ifdef USE_VK_PBR
	uint32_t		vk_pbr_flags;
	uint32_t		vk_pbr_pipeline[2];
	image_t			*normalMap;
	image_t			*physicalMap;

	uint32_t		normalMapType;
	uint32_t		physicalMapType;

	vec4_t			normalScale;
	vec4_t			specularScale;
	float			parallaxBias;
#endif
#ifdef USE_VBO
	uint32_t		rgb_offset[NUM_TEXTURE_BUNDLES]; // within current shader
	uint32_t		tex_offset[NUM_TEXTURE_BUNDLES]; // within current shader
#endif
} shaderStage_t;

struct shaderCommands_s;

#define LIGHTMAP_2D			-4		// shader is for 2D rendering
#define LIGHTMAP_BY_VERTEX	-3		// pre-lit triangle models
#define LIGHTMAP_WHITEIMAGE	-2
#define	LIGHTMAP_NONE		-1

typedef enum {
	FP_NONE,		// surface is translucent and will just be adjusted properly
	FP_EQUAL,		// surface is opaque but possibly alpha tested
	FP_LE,			// surface is trnaslucent, but still needs a fog pass (fog surface)
	FP_GLFOG
} fogPass_t;

typedef struct skyParms_s {
	float		cloudHeight;
	image_t* outerbox[6], * innerbox[6];

	// The six outer faces gathered into one cube, so the sky can be sampled by
	// direction instead of by face. NULL when the faces could not be read, which
	// is not an error - the box path still works and is what draws then.
	image_t*	cube;
} skyParms_t;

typedef struct fogParms_s {
	vec3_t	color;
	float	depthForOpaque;
} fogParms_t;

// What a shader costs to draw into depth alone, which is a different question
// from what it costs to draw properly. The depth pre-pass asks it once, at load
// time, rather than working it out per surface per frame.
//
// SKIP is not "cheap", it is "must not": a blended surface does not own the
// depth of the pixels it covers, and writing its depth early would occlude
// whatever is meant to show through it.
typedef enum {
	DEPTHPREPASS_ALPHATESTED,	// needs its texture and its alpha test to know the shape
	DEPTHPREPASS_SIMPLE,		// geometry alone decides the shape
	DEPTHPREPASS_SKIP			// contributes no depth of its own
} depthPrepass_t;

// A liquid surface, and which one.
//
// The renderer reads shader->contentFlags for this, and the surfaceparm table
// already knows lava and slime alongside water, so all three cost the same
// nothing to recognise. Only water is shaded today; the others are here so that
// the field is a kind rather than a boolean, because a boolean called isWater
// is the thing that has to be found and changed the day slime arrives.
typedef enum {
	LIQUID_NONE = 0,
	LIQUID_WATER,
	LIQUID_SLIME,
	LIQUID_LAVA,

	// Water that FALLS, which is not the same surface with a different normal.
	//
	// Everything the still-water path computes is about a body of liquid seen
	// from above: waves in the horizontal plane, absorption with depth, a
	// caustic cast on the bottom, a sky reflection at grazing angles. A
	// waterfall has none of those. It has a direction of travel down the face
	// it clings to, ripples stretched along that direction, and nothing at all
	// underneath it.
	//
	// Retail does not mark them and cannot be re-authored: textures/yavin/
	// waterfall carries surfaceparm slick and four stages scrolling downward at
	// four speeds, and no water contents anywhere. So this kind is reached by
	// the material saying so - df3Liquid fall - and the materials retail ships
	// are named in a shader file of ours that adds nothing but the word.
	LIQUID_FALL,
	LIQUID_SWAMP,
	LIQUID_NUM_TYPES
} liquidType_t;

static inline df3::dfm::LiquidKind R_ToDfmLiquidKind( liquidType_t t ) {
	switch ( t ) {
	case LIQUID_WATER: return df3::dfm::LiquidKind::Water;
	case LIQUID_SLIME: return df3::dfm::LiquidKind::Slime;
	case LIQUID_LAVA:  return df3::dfm::LiquidKind::Lava;
	case LIQUID_FALL:  return df3::dfm::LiquidKind::Fall;
	case LIQUID_SWAMP: return df3::dfm::LiquidKind::Swamp;
	default:           return df3::dfm::LiquidKind::None;
	}
}

static inline liquidType_t R_FromDfmLiquidKind( df3::dfm::LiquidKind k ) {
	switch ( k ) {
	case df3::dfm::LiquidKind::Water: return LIQUID_WATER;
	case df3::dfm::LiquidKind::Slime: return LIQUID_SLIME;
	case df3::dfm::LiquidKind::Lava:  return LIQUID_LAVA;
	case df3::dfm::LiquidKind::Fall:  return LIQUID_FALL;
	case df3::dfm::LiquidKind::Swamp: return LIQUID_SWAMP;
	default:                          return LIQUID_NONE;
	}
}

typedef struct shader_s {
	char		name[MAX_QPATH];					// game path, including extension
	int			lightmapSearchIndex[MAXLIGHTMAPS];	// for a shader to match, both name and lightmapIndex must match
	int			lightmapIndex[MAXLIGHTMAPS];		// for a shader to match, both name and lightmapIndex must match
	byte		styles[MAXLIGHTMAPS];

	int			index;								// this shader == tr.shaders[index]
	int			sortedIndex;						// this shader == tr.sortedShaders[sortedIndex]

	float		sort;								// lower numbered shaders draw before higher numbered

	int			surfaceFlags;						// if explicitlyDefined, this will have SURF_* flags
	int			contentFlags;

	qboolean	defaultShader;						// we want to return index 0 if the shader failed to
													// load for some reason, but R_FindShader should
													// still keep a name allocated for it, so if
													// something calls RE_RegisterShader again with
													// the same name, we don't try looking for it again
	qboolean	explicitlyDefined;					// found in a .shader file
	qboolean	entityMergable;						// merge across entites optimizable (smoke, blood)

	qboolean	isSky;
	skyParms_t	*sky;

	// SKY-07: the surface is a hole onto a cube, sampled by where the eye is
	// looking rather than by its own texture coordinates.
	//
	// Not the sky, and the difference is the whole point: this is ordinary map
	// or model geometry, in the world, at its own depth, with its own shape as
	// the mask. What changes is only where the colour comes from. Outcast draws
	// space behind the Raven's canopy as six quads wrapped round the scene,
	// wearing one scrolling texture at two scales; the shape is right and the
	// shading is not.
	//
	// NULL means the key was absent or the six faces could not be read, and in
	// both cases the shader keeps its ordinary stages and draws as it always
	// did. See ParseBackdropCube.
	image_t		*backdropCube;

	// Whether this shader has already said it drew through the cube. See the
	// note in RB_StageIteratorBackdrop: it splits "the key did nothing" from
	// "the key drew the wrong thing", which are different bugs and were
	// confused for three runs.
	qboolean	backdropReported;
	fogParms_t	fogParms;

	float		portalRange;						// distance to fog out at
	float		portalRangeR;

	int			multitextureEnv;					// 0, GL_MODULATE, GL_ADD (FIXME: put in stage)

	cullType_t	cullType;							// CT_FRONT_SIDED, CT_BACK_SIDED, or CT_TWO_SIDED
	qboolean	polygonOffset;						// set for decals and other items that must be offset

	unsigned	noMipMaps:1;						// for console fonts, 2D elements, etc.
	unsigned	noPicMip:1;							// for images that must always be full resolution
	unsigned	noLightScale:1;
	unsigned	noTC:1;								// for images that don't want to be texture compressed (eg skies)

	fogPass_t	fogPass;							// draw a blended pass, possibly with depth test equals

	depthPrepass_t	depthPrepass;					// how this shader takes part in the depth pre-pass

	qboolean	fogCollapse;
	int			tessFlags;
	
	shaderStage_t	*stages[MAX_SHADER_STAGES];
	deformStage_t	*deforms[MAX_SHADER_DEFORMS];

	short		numDeforms;
	short		numUnfoggedPasses;

#ifdef USE_PMLIGHT
	int			lightingStage;
	int			lightingBundle;
#endif

	void		(*optimalStageIteratorFunc)(void);

	float		clampTime;							// time this shader is clamped to
	float		timeOffset;                         // current time offset for this shader

	
	qboolean	useDistortion;

	// Which liquid this material is, if any - see liquidType_t.
	//
	// Set once when the shader is finished, because that is where contentFlags
	// is known; whether the new path is actually taken is decided per draw from
	// r_liquids, so the two paths can be compared inside one run.
	liquidType_t	liquidType;

	// Which of this material's stages the liquid path takes over, and the rest
	// are not drawn at all. See FindLiquidStage.
	int				liquidStage;

	// What the material said about itself with df3Liquid, and whether it said
	// anything. Two fields rather than a sentinel because LIQUID_NONE is a
	// legitimate answer: "this is not a liquid, whatever its contents say" is
	// how a map turns the path off for one surface.
	liquidType_t	liquidOverride;
	qboolean		liquidOverridden;

	// Typed physical parameters for TYPE_LIQUID surfaces (VOL-05), populated
	// directly from .dfm AST (bypassing ToShaderBody) or preset by liquidType.
	df3::dfm::LiquidParams liquidParams;
	qboolean		hasLiquidParams;

	// df3DistanceField: this material's image is a field, not a picture, and
	// the first stage is drawn with the shader that resolves one.
	qboolean		distanceField;

	// A hand-built stand-in for light travelling through air: the beam under a
	// lamp, the shaft through a window. It is ordinary brush geometry with an
	// additive gradient stretched over it, and it is what volumetric fog is
	// meant to replace - so on a map that has both, the new light lands on top
	// of the old fake one and the room is lit twice.
	//
	// Recognised by what the material DOES, not by its name. See the note at
	// R_IsFakeLightVolume in tr_shader.cpp, which also records the measurement:
	// thirteen materials in retail Academy, none in Outcast, no false positives.
	qboolean	fakeLightVolume;

	// What the material said about that, if it said anything: 1 yes, -1 no,
	// 0 nothing - decide from the shape. Parse-time only; nothing outside
	// FinishShader reads it.
	int			lightVolumeOverride;

	qboolean	hasGlow;							// True if this shader has a stage with glow in it (just an optimization).

	int			hasScreenMap;

#ifdef USE_VK_PBR
	qboolean	hasPBR;
#endif

	struct {
		int			num_stages;
		uint32_t	ssbo_index;
	} surface_sprites;


#ifdef USE_VBO
	// VBO structures
	qboolean	isStaticShader;
	int			svarsSize;
	int			iboOffset;
	int			vboOffset;
	int			normalOffset;
	int			numIndexes;
	int			numVertexes;
	int			curVertexes;
	int			curIndexes;
#ifdef USE_VK_PBR
	int			qtangentOffset;
	int			lightdirOffset;
#endif
#endif

	struct shader_s		*remappedShader;			// current shader this one is remapped too
	struct	shader_s	*next;
} shader_t;

/*
Ghoul2 Insert Start
*/
 // bogus little registration system for hit and location based damage files in hunk memory
typedef struct hitMatReg_s {
	byte	*loc;
	int		width;
	int		height;
	char	name[MAX_QPATH];
} hitMatReg_t;

#define MAX_HITMAT_ENTRIES 1000

extern hitMatReg_t		hitMatReg[MAX_HITMAT_ENTRIES];

/*
Ghoul2 Insert End
*/


// trRefdef_t holds everything that comes in refdef_t,
// as well as the locally generated scene information
typedef struct trRefdef_s {
	int					x, y, width, height;
	float				fov_x, fov_y;
	vec3_t				vieworg;
	matrix3_t			viewaxis;					// transformation matrix

	int					time;						// time in milliseconds for shader effects and other time dependent rendering issues
	int					frametime;
	int					rdflags;					// RDF_NOWORLDMODEL, etc

	// 1 bits will prevent the associated area from rendering at all
	byte				areamask[MAX_MAP_AREA_BYTES];
	qboolean			areamaskModified;			// qtrue if areamask changed since last scene

	float				floatTime;					// tr.refdef.time / 1000.0

	char				text[MAX_RENDER_STRINGS][MAX_RENDER_STRING_LENGTH];	// text messages for deform text shaders

	int					num_entities;
	trRefEntity_t		*entities;

	int					num_dlights;
	struct dlight_s		*dlights;

	int					numPolys;
	struct srfPoly_s	*polys;

	int					numDrawSurfs;
	struct drawSurf_s	*drawSurfs;

#ifdef USE_PMLIGHT
	int					numLitSurfs;
	struct litSurf_s	*litSurfs;
#endif

	qboolean			switchRenderPass;
	qboolean			needScreenMap;

	// Single-player's light amplification goggles. The rdflags carry the same
	// news to the game side; this is the copy the renderer reads on every fog
	// lookup, which is often enough to be worth not masking a bit each time.
	qboolean			doLAGoggles;
} trRefdef_t;


//=================================================================================

// skins allow models to be retextured without modifying the model file
#ifndef USE_OPENJK
typedef struct {
	char		name[MAX_QPATH];
	shader_t	*shader;
} skinSurface_t;

typedef struct skin_s {
	char			name[MAX_QPATH];		// game path, including extension
	int				numSurfaces;
	skinSurface_t	*surfaces[128];
} skin_t;
#else
typedef _skinSurface_t skinSurface_t;
#endif

typedef struct fog_s {
	int				originalBrushNumber;
	vec3_t			bounds[2];

	vec4_t			color;
	unsigned		colorInt;				// in packed byte format
	unsigned char	colorRGBA[4];			// in packed byte format

	float			tcScale;				// texture coordinate vector scales
	fogParms_t		parms;

	// for clipping distance in fog when outside
	qboolean		hasSurface;
	float			surface[4];
} fog_t;

typedef struct {
	float			eyeT;
	qboolean		eyeOutside;
	vec4_t			fogDistanceVector;
	vec4_t			fogDepthVector;
	const float		*fogColor; // vec4_t
} fogProgramParms_t;

typedef enum {
	PV_NONE = 0,
	PV_PORTAL,								// this view is through a portal
	PV_MIRROR,								// portal + inverted face culling
	PV_COUNT
} portalView_t;

typedef struct viewParms_s {
	orientationr_t	ori;					// Can't use "or" as it is a reserved word with gcc DREWS 2/2/2002
	orientationr_t	world;
	vec3_t			pvsOrigin;				// may be different than or.origin for portals
	portalView_t	portalView;				// define view type for default, portal or mirror 
	int				frameSceneNum;			// copied from tr.frameSceneNum
	int				frameCount;				// copied from tr.frameCount
	cplane_t		portalPlane;			// clip anything behind this if mirroring
	int				viewportX, viewportY, viewportWidth, viewportHeight;
	int				scissorX, scissorY, scissorWidth, scissorHeight;
	float			fovX, fovY;
	float			projectionMatrix[16];
	cplane_t		frustum[5];
	vec3_t			visBounds[2];
	float			zFar;
	float			zNear;
#ifdef USE_PMLIGHT
	// each view will have its own dlight set
	unsigned int	num_dlights;
	struct dlight_s	*dlights;

	// THE SUN'S CASCADES, WHICH ARE LIGHTS ONLY IN THE ONE SENSE THAT MATTERS
	// HERE.
	//
	// A cascade is a sphere - SunShadowFit returns its centre and its radius -
	// and the world walk that gathers what can cast into a lamp culls against
	// exactly that: an origin and a radius. So a cascade is written down as a
	// dlight_t and the whole of R_RecursiveLightNode, R_LightCullSurface and
	// R_AddShadowSurf works on it unchanged, with no second copy of any of it.
	//
	// They are NOT in the dlights array, and that is the point of the
	// separation: everything downstream of that array lights a surface with
	// what it finds there, and these must light nothing. The sun reaches the
	// picture through the light UBO, once, as a direction - not as four lamps
	// hanging in the air where the camera happens to be looking.
	//
	// Inline rather than a pointer into the frame's memory because there are
	// at most four and they are copied to the back end with the rest of this
	// structure; the litSurf_t lists they carry are in the frame's memory the
	// same way a dlight's are.
	int				num_sunCascades;
	struct dlight_s	sunCascade[MAX_SUN_CASCADES];

	// What the fill draws each cascade with, and what the shader has to be
	// given to read it back: the view and the projection, the distance at which
	// this cascade takes over from the one in front of it, and the depth range
	// the orthographic projection was built with.
	float			sunCascadeView[MAX_SUN_CASCADES][16];
	float			sunCascadeProj[MAX_SUN_CASCADES][16];
	float			sunCascadeSplit[MAX_SUN_CASCADES + 1];

	// How thick each cascade's box is, along the sun. The depth a fragment
	// reads back is a fraction of THIS, so it is what turns r_shadowMapBias
	// from a distance in world units into the number the comparison wants -
	// and it differs per cascade, which is the whole reason it is an array.
	float			sunCascadeDepth[MAX_SUN_CASCADES];
	float			sunCascadeFar;
#endif

	cubemap_t		*targetCube;
	int				targetCubeLayer;
} viewParms_t;

/*
==============================================================================

SURFACES

==============================================================================
*/
// any changes in surfaceType must be mirrored in rb_surfaceTable[]
typedef enum surfaceType_e {
	SF_BAD,
	SF_SKIP,				// ignore
	SF_FACE,
	SF_GRID,
	SF_TRIANGLES,
	SF_POLY,
	SF_MDV,
	SF_MDX,
	SF_FLARE,
	SF_ENTITY,				// beams, rails, lightning, etc that can be determined by entity
	SF_VBO_MDVMESH,
	SF_SPRITES,

	SF_NUM_SURFACE_TYPES,

	SF_MAX = 0x7fffffff				// ensures that sizeof( surfaceType_t ) == sizeof( int )
} surfaceType_t;

typedef struct drawSurf_s {
	uint32_t			sort;			// bit combination for fast compares
	surfaceType_t		*surface;		// any of surface*_t
	int					fogIndex;
} drawSurf_t;

#ifdef USE_PMLIGHT
typedef struct litSurf_s {
	uint32_t			sort;			// bit combination for fast compares
	int					fogIndex;
	surfaceType_t		*surface;		// any of surface*_t
	struct litSurf_s	*next;
} litSurf_t;
#endif


#define	MAX_PATCH_SIZE		32			// max dimensions of a patch mesh in map file
#define	MAX_GRID_SIZE		65			// max dimensions of a grid mesh in memory

// when cgame directly specifies a polygon, it becomes a srfPoly_t
// as soon as it is called
typedef struct srfPoly_s {
	surfaceType_t	surfaceType;
	qhandle_t		hShader;
	int				fogIndex;
	int				numVerts;
	polyVert_t		*verts;
} srfPoly_t;

typedef struct srfDisplayList_s {
	surfaceType_t	surfaceType;
	int				listNum;
} srfDisplayList_t;

typedef struct srfFlare_s {
	surfaceType_t	surfaceType;
	vec3_t			origin;
	vec3_t			normal;
	vec3_t			color;
	shader_t		*shader;
} srfFlare_t;


#ifdef USE_VBO_SS
#define SS_MAX_GROUP						1024
#define SS_MAX_GROUP_CMD					1024

#define SS_ENT_BITS							11
#define SS_VBO_BITS							10
// Where the scene depth is resolved for soft particles - see the note on
// SS_UNDERWATER. A named constant rather than the number, because the sort
// order has been renumbered once already and a literal here would have gone on
// compiling and stopped meaning anything.
#define SOFT_PARTICLE_INSERT_POINT			((float)SS_UNDERWATER)

#define SS_FOG_BITS							7
#define SS_ENT_MASK							((1U << SS_ENT_BITS) - 1)
#define SS_VBO_MASK							((1U << SS_VBO_BITS) - 1)
#define SS_FOG_MASK							((1U << SS_FOG_BITS) - 1)

#define SS_PACK_SURF_BITS(ent,vbo,fog)		(((ent) & SS_ENT_MASK) | (((vbo) & SS_VBO_MASK) << SS_ENT_BITS) | (((fog) & SS_FOG_MASK) << (SS_ENT_BITS + SS_VBO_BITS)))
#define SS_PACK_SSBO_BITS(index, offset)	((uint32_t)(((uint32_t)(index) << 16) | ((uint32_t)(offset) & 0xFFFF)))

#define SS_UNPACK_SSBO_INDEX(packed)		( ( packed ) >> 16 )
#define SS_UNPACK_SSBO_OFFSET(packed)		( ( packed ) & 0xFFFF )
#define SS_UNPACK_ENT(surf_bits)			((surf_bits) & SS_ENT_MASK)
#define SS_UNPACK_VBO(surf_bits)			(((surf_bits) >> SS_ENT_BITS) & SS_VBO_MASK)
#define SS_UNPACK_FOG(surf_bits)			(((surf_bits) >> (SS_ENT_BITS + SS_VBO_BITS)) & SS_FOG_MASK)

struct sprite_t
{
	vec4_t		position;
	vec3_t		normal;
	color4ub_t	color;
	vec2_t		widthHeight;
	vec2_t		skew;
};

struct spriteStage_t
{
	shader_t				*shader;
	VBO_t					*vbo;
	const surfaceSprite_t	*sprite;
	int						firstInstance;
	int						instanceCount;
	int						fogIndex;
};

typedef struct {
	shader_t		*shader;
	uint32_t		surf_bits;	// ent/vbo/fog
	uint32_t		ssbo_bits;	// index/offset
} vk_ss_group_def_t;

typedef struct { // indirect command
	int numInstances;
	int firstInstance;
} vk_ss_group_cmd_t;

typedef struct {
	vk_ss_group_def_t	def;
	vk_ss_group_cmd_t	cmd[SS_MAX_GROUP_CMD];
	int					num_commands;
} vk_ss_group_t;

typedef struct {
	surfaceType_t	surfaceType;
} srfSprites_t;
#endif


#ifdef USE_VK_PBR			// sqeeuzed in a vec3 for normals
#define VERTEX_LM			8
#define	VERTEXSIZE			( 9 + ( MAXLIGHTMAPS * 3 ) )
#define	VERTEX_COLOR		( 8 + ( MAXLIGHTMAPS * 2 ) )
#else
#define VERTEX_LM			5
#define	VERTEXSIZE			( 6 + ( MAXLIGHTMAPS * 3 ) )
#define	VERTEX_COLOR		( 5 + ( MAXLIGHTMAPS * 2 ) )
#endif
#define	VERTEX_FINAL_COLOR	( 5 + ( MAXLIGHTMAPS * 3 ) )

typedef struct srfVert_s {
	vec3_t		xyz;
	float		st[2];
	float		lightmap[MAXLIGHTMAPS][2];
	float		uv2[2];
	vec3_t		normal;
#ifdef USE_VK_PBR
	vec4_t		qtangent;
	vec4_t		lightdir;
#endif
	byte		color[MAXLIGHTMAPS][4];
} srfVert_t;

#ifdef _G2_GORE
typedef struct
{
	vec4_t		verts;
	vec4_t		normals;
	vec2_t		texcoords;
	byte		bonerefs[4];
	byte		weights[4];
	vec4_t		tangents;
} g2GoreVert_t;

typedef struct srfG2GoreSurface_s
{
	surfaceType_t   surfaceType;

	// indexes
	int             numIndexes;
	glIndex_t      *indexes;

	// vertexes
	int             numVerts;
	g2GoreVert_t    *verts;

	// BSP VBO offsets
	int             firstVert;
	int             firstIndex;

} srfG2GoreSurface_t;

#endif
typedef struct srfGridMesh_s {
	surfaceType_t	surfaceType;

	// culling information
	vec3_t			meshBounds[2];
	vec3_t			localOrigin;
	float			meshRadius;

	// lod information, which may be different
	// than the culling information to allow for
	// groups of curves that LOD as a unit
	vec3_t			lodOrigin;
	float			lodRadius;
	int				lodFixed;
	int				lodStitched;

#ifdef USE_VBO
	int				vboItemIndex;
	int				vboExpectIndices;
	int				vboExpectVertices;
#endif

	// vertexes
	int				width, height;
	float			*widthLodError;
	float			*heightLodError;
	srfVert_t		verts[1];				// variable sized
} srfGridMesh_t;

typedef struct srfSurfaceFace_s {
	surfaceType_t	surfaceType;
	cplane_t		plane;

#ifdef USE_VBO
	int				vboItemIndex;
#endif
	float			*normals;
#ifdef USE_VK_PBR
	float			*qtangents;
	float			*lightdir;
#endif

	// triangle definitions (no normals at points)
	int				numPoints;
	int				numIndices;
	int				ofsIndices;

	float			points[1][VERTEXSIZE];	// variable sized
											// there is a variable length list of indices here also
} srfSurfaceFace_t;

// misc_models in maps are turned into direct geometry by q3map
typedef struct srfTriangles_s {
	surfaceType_t	surfaceType;

#ifdef USE_VBO
	int				vboItemIndex;
#endif
	// culling information (FIXME: use this!)
	vec3_t			bounds[2];
//	vec3_t			localOrigin;
//	float			radius;

	// triangle definitions
	int				numIndexes;
	int				*indexes;

	int				numVerts;
	srfVert_t		*verts;
} srfTriangles_t;

extern	void (*rb_surfaceTable[SF_NUM_SURFACE_TYPES])(void *);

// A refEntity type by name, for messages. See tr_surface.cpp.
const char *RE_EntityTypeName( int type );

// Every file-backed texture read from disk again and uploaded with the settings
// in force now - the TEXTURES rung. See vk_image.cpp.
void		R_ReloadImages( void );

/*
==============================================================================

BRUSH MODELS

==============================================================================
*/
//
// in memory representation
//

#define	SIDE_FRONT	0
#define	SIDE_BACK	1
#define	SIDE_ON		2

#define CULLINFO_NONE   0
#define CULLINFO_BOX    1
#define CULLINFO_SPHERE 2
#define CULLINFO_PLANE  4

typedef struct cullinfo_s {
	int             type;
	vec3_t          bounds[2];
	vec3_t			localOrigin;
	float			radius;
	cplane_t        plane;
} cullinfo_t;

typedef struct msurface_s {
	int					viewCount;		// if == tr.viewCount, already added
	struct shader_s		*shader;
	int					fogIndex;
	int                 cubemapIndex;
	cullinfo_t          cullinfo;
#ifdef USE_PMLIGHT
	int					vcVisible;		// if == tr.viewCount, is actually VISIBLE in this frame, i.e. passed facecull and has been added to the drawsurf list
	int					lightCount;		// if == tr.lightCount, already added to the litsurf list for the current light
#endif

	struct {
		uint32_t		num_stages;
		spriteStage_t	*stage;
	} surface_sprites;

	surfaceType_t		*data;			// any of srf*_t
} msurface_t;

#define	CONTENTS_NODE		-1

typedef struct mnode_s {
	// common with leaf and node
	int				contents;		// -1 for nodes, to differentiate from leafs
	int				visframe;		// node needs to be traversed if current
	vec3_t			mins, maxs;		// for bounding box culling
	struct mnode_s	*parent;

	// node specific
	cplane_t		*plane;
	struct mnode_s	*children[2];

	// leaf specific
	int				cluster;
	int				area;

	msurface_t		**firstmarksurface;
	int				nummarksurfaces;
} mnode_t;

typedef struct bmodel_s {
	vec3_t		bounds[2];			// for culling
	msurface_t	*firstSurface;
	int			numSurfaces;
} bmodel_t;

typedef struct
{
	byte		ambientLight[MAXLIGHTMAPS][3];
	byte		directLight[MAXLIGHTMAPS][3];
	byte		styles[MAXLIGHTMAPS];
	byte		latLong[2];
} mgrid_t;

namespace df3 { namespace dfl_runtime { struct HdrGridCell; } }


typedef struct world_s {
	char		name[MAX_QPATH];		// ie: maps/tim_dm2.bsp
	char		baseName[MAX_QPATH];	// ie: tim_dm2

	int			dataSize;

	int			numShaders;
	dshader_t	*shaders;

	bmodel_t	*bmodels;

	int			numplanes;
	cplane_t	*planes;

	int			numnodes;				// includes leafs
	int			numDecisionNodes;
	mnode_t		*nodes;

	int			numsurfaces;
	msurface_t	*surfaces;

	int			nummarksurfaces;
	msurface_t	**marksurfaces;

	int			numfogs;
	fog_t		*fogs;
	int			globalFog;


	vec3_t		lightGridOrigin;
	vec3_t		lightGridSize;
	vec3_t		lightGridInverseSize;
	int			lightGridBounds[3];

	int			lightGridOffsets[8];

	vec3_t		lightGridStep;

	mgrid_t		*lightGridData;
	word		*lightGridArray;
	df3::dfl_runtime::HdrGridCell *lightGridDataHdr;
	uint32_t	*lightGridArray32;
	uint32_t	dflBakerVersion;		// 0 = retail transitional / BSP, >= 1 = DF3 HDR baker
	int			numGridDataElements;	// how many cells lightGridArray may name
	int			numGridArrayElements;


	int			numClusters;
	int			clusterBytes;
	const byte	*vis;					// may be passed in by CM_LoadMap to save space

	byte		*novis;					// clusterBytes of 0xff

	char		*entityString;
	char		*entityParsePoint;

	// THE CONTROL POINTS OF EVERY PATCH, kept so that the map can be
	// tessellated again without being loaded again.
	//
	// A patch is stored in the file as a small mesh of control points and
	// turned into a grid of vertices at load time by R_SubdividePatchToGrid.
	// Everything after that reads the grid; the control points were on the
	// stack in ParseMesh and gone by the next surface. So r_subdivisions, which
	// decides how fine that grid is, could only ever be answered by loading the
	// map again - a black screen and a loading bar for a slider.
	//
	// Keeping them is cheap, and it was measured rather than assumed before
	// being chosen: over every retail map of both games the worst single one
	// has 19848 control points, which at sizeof(srfVert_t) is about 2.2 MB.
	// Re-reading the BSP instead would have saved that and cost a twenty
	// megabyte file read plus repeating the lightmap packing arithmetic.
	int			numPatches;
	struct patchControl_s {
		int			surface;		// index into surfaces
		int			width;
		int			height;
		srfVert_t	*points;		// width * height of them
	}			*patches;
	struct dfwRenderData_s *dfw;	// non-null when loaded from .dfw (FMT-03)
} world_t;

//======================================================================

/*
==============================================================================
MDV MODELS - meta format for vertex animation models like .md2, .md3, .mdc
==============================================================================
*/
typedef struct
{
	float           bounds[2][3];
	float           localOrigin[3];
	float           radius;
} mdvFrame_t;

typedef struct
{
	float           origin[3];
	float           axis[3][3];
} mdvTag_t;

typedef struct
{
	char            name[MAX_QPATH];	// tag name
} mdvTagName_t;

typedef struct
{
	vec3_t          xyz;
	vec3_t          normal;
	vec3_t          tangent;
	vec3_t          bitangent;
} mdvVertex_t;

typedef struct
{
	float           st[2];
} mdvSt_t;

typedef struct mdvSurface_s
{
	surfaceType_t   surfaceType;

	char            name[MAX_QPATH];	// polyset name

	int             numShaderIndexes;
	int				*shaderIndexes;

	int             numVerts;
	mdvVertex_t    *verts;
	mdvSt_t        *st;

	int             numIndexes;
	glIndex_t      *indexes;

	struct mdvModel_s *model;
} mdvSurface_t;

typedef struct srfVBOMDVMesh_s
{
	surfaceType_t   surfaceType;

	struct mdvModel_s *mdvModel;
	struct mdvSurface_s *mdvSurface;

	// backEnd stats
	int				indexOffset;
	int             numIndexes;
	int             numVerts;
	glIndex_t       minIndex;
	glIndex_t       maxIndex;

	// static render data
	VBO_t          *vbo;
	IBO_t          *ibo;
} srfVBOMDVMesh_t;

typedef struct mdvModel_s
{
	int             numFrames;
	mdvFrame_t     *frames;

	int             numTags;
	mdvTag_t       *tags;
	mdvTagName_t   *tagNames;

	int             numSurfaces;
	mdvSurface_t   *surfaces;

	int             numVBOSurfaces;
	srfVBOMDVMesh_t  *vboSurfaces;

	int             numSkins;
} mdvModel_t;

#ifdef USE_VBO_GHOUL2
typedef struct mdxmVBOMesh_s
{
	surfaceType_t surfaceType;

	int indexOffset;
	int minIndex;
	int maxIndex;
	int numIndexes;
	int numVertexes;

	VBO_t *vbo;
	IBO_t *ibo;
} mdxmVBOMesh_t;

typedef struct mdxmVBOModel_s
{
	int numVBOMeshes;
	mdxmVBOMesh_t *vboMeshes;

	VBO_t *vbo;
	IBO_t *ibo;
} mdxmVBOModel_t;
#endif

typedef struct mdxmData_s
{
	mdxmHeader_t	*header;
#ifdef USE_VBO_GHOUL2
	mdxmVBOModel_t	*vboModels;
#endif
} mdxmData_t;


typedef enum {
	MOD_BAD,
	MOD_BRUSH,
	MOD_MESH,
	/*
	Ghoul2 Insert Start
	*/
	MOD_MDXM,
	MOD_MDXA
	/*
	Ghoul2 Insert End
	*/

} modtype_t;

typedef struct model_s {
	char		name[MAX_QPATH];
	modtype_t	type;
	int			index;				// model = tr.models[model->mod_index]

	int			dataSize;			// just for listing purposes
	struct // union presents issues with glm world models like weapons ..
	{
		bmodel_t		*bmodel;			// type == MOD_BRUSH
		mdvModel_t		*mdv[MD3_MAX_LODS];	// type == MOD_MESH
		mdxmData_t		*glm;				// type == MOD_MDXM which is a GHOUL II Mesh file NOT a GHOUL II animation file
		mdxaHeader_t	*gla;				// type == MOD_MDXA which is a GHOUL II Animation file
	} data;

	int	numLods;
} model_t;

#define	MAX_MOD_KNOWN	1024

void		R_ModelInit ( void );

model_t		*R_GetModelByHandle( qhandle_t hModel );
int			R_LerpTag( orientation_t *tag, qhandle_t handle, int startFrame, int endFrame,
					 float frac, const char *tagName );
void		R_ModelBounds( qhandle_t handle, vec3_t mins, vec3_t maxs );

void		R_Modellist_f ( void );

//====================================================


#define	MAX_DRAWIMAGES			4096
#define	MAX_LIGHTMAPS			256
#define	MAX_SKINS				1024

#define	MAX_DRAWSURFS			0x10000
#define	DRAWSURF_MASK			( MAX_DRAWSURFS - 1 )

/*
the drawsurf sort data is packed into a single 32 bit value so it can be
compared quickly during the qsorting process
*/

#define	QSORT_CUBEMAP_SHIFT		0
#define QSORT_CUBEMAP_BITS		6
#define QSORT_CUBEMAP_MASK		((1 << QSORT_CUBEMAP_BITS) - 1)

#define QSORT_ENTITYNUM_SHIFT	(QSORT_CUBEMAP_SHIFT + QSORT_CUBEMAP_BITS)
#define QSORT_ENTITYNUM_BITS	REFENTITYNUM_BITS
#define QSORT_ENTITYNUM_MASK	((1 << QSORT_ENTITYNUM_BITS) - 1)

#define	QSORT_SHADERNUM_SHIFT	(QSORT_ENTITYNUM_SHIFT + QSORT_ENTITYNUM_BITS)
#define QSORT_SHADERNUM_BITS	SHADERNUM_BITS
#define QSORT_SHADERNUM_MASK	((1 << QSORT_SHADERNUM_BITS) - 1)

// The top bit, and the last one available: 6 cubemap + 11 entity + 14 shader
// fills bits 0 to 30 exactly. Set for surfaces that must be drawn after
// everything else - today that is RF_ALPHA_FADE, whose whole point is to fade
// over an already-drawn scene. Because it is the most significant bit of the
// key, sorting by the key sorts those surfaces last for free.
//
// The single-player renderer does the same thing by ORing 0x80000000 into a
// pre-shifted entity number. That does not transplant here: this renderer packs
// the key differently and builds it in R_CreateSortKey, so the bit gets a
// proper field instead of being smuggled in.
#define QSORT_POSTRENDER_SHIFT	(QSORT_SHADERNUM_SHIFT + QSORT_SHADERNUM_BITS)
#define QSORT_POSTRENDER_BITS	1
#define QSORT_POSTRENDER_MASK	((1 << QSORT_POSTRENDER_BITS) - 1)

#if QSORT_POSTRENDER_SHIFT + QSORT_POSTRENDER_BITS > 32
	#error "Sort field needs to be expanded"
#endif

// HOW MANY PROBES THE SORT KEY CAN NAME, which is a smaller number than the
// loader used to accept. The key is full - 6 + 11 + 14 + 1 is exactly 32 bits -
// so the cubemap field cannot be widened without taking a bit from the entity
// or the shader, and neither has one to give.
//
// Index 0 in the field means "no cubemap": R_CubemapForPoint answers i + 1, and
// vk_shade_geometry reads tr.cubemaps[tess.cubemapIndex - 1]. So the field names
// at most QSORT_CUBEMAP_MASK real probes, and the sixty-fourth wraps to 0 -
// which does not read out of bounds, it reads somebody else's environment and
// looks like a lighting bug. See IBL-03.
#define MAX_CUBEMAPS			QSORT_CUBEMAP_MASK

/*
** performanceCounters_t
*/
typedef struct frontEndCounters_s {
	int		c_sphere_cull_patch_in, c_sphere_cull_patch_clip, c_sphere_cull_patch_out;
	int		c_box_cull_patch_in, c_box_cull_patch_clip, c_box_cull_patch_out;
	int		c_sphere_cull_md3_in, c_sphere_cull_md3_clip, c_sphere_cull_md3_out;
	int		c_box_cull_md3_in, c_box_cull_md3_clip, c_box_cull_md3_out;

	int		c_leafs;
	int		c_dlightSurfaces;
	int		c_dlightSurfacesCulled;
#ifdef USE_PMLIGHT
	int		c_light_cull_out;
	int		c_light_cull_in;
	int		c_lit_leafs;
	int		c_lit_surfs;
	// Counted separately from the lit ones, and printed separately, because
	// "the shadow map has nothing in it" and "the light lights nothing" are
	// different sentences with the same picture.
	int		c_shadow_surfs;
	int		c_lit_culls;
	int		c_lit_masks;
#endif
} frontEndCounters_t;

#define	FOG_TABLE_SIZE		256
#define FUNCTABLE_SIZE		1024
#define FUNCTABLE_SIZE2		10
#define FUNCTABLE_MASK		( FUNCTABLE_SIZE - 1 )

// the renderer front end should never modify glstate_t
typedef struct glstate_s {
	int			currenttextures[2];
	qboolean	finishCalled;
	int			texEnv[2];
	int			faceCulling;
	uint32_t	glStateBits;
} glstate_t;

typedef struct glstatic_s {
	// unmodified width/height according to actual \r_mode*
	int windowWidth;
	int windowHeight;
	int captureWidth;
	int captureHeight;
	int initTime;
} glstatic_t;

typedef enum {
	MI_NONE,
	MI_NVX,
	MI_ATI
} memInfo_t;

typedef enum {
	TCR_NONE = 0x0000,
	TCR_RGTC = 0x0001,
	TCR_BPTC = 0x0002,
} textureCompressionRef_t;

// We can't change glConfig_t without breaking DLL/vms compatibility, so
// store extensions we have here.
typedef struct {
	qboolean    intelGraphics;
	qboolean	occlusionQuery;

	int glslMajorVersion;
	int glslMinorVersion;
	int glslMaxAnimatedBones;

	memInfo_t memInfo;

	qboolean	framebufferObject;
	int			maxRenderbufferSize;
	int			maxColorAttachments;

	textureCompressionRef_t textureCompression;
	qboolean				textureFloat;
	
	qboolean swizzleNormalmap;

	qboolean framebufferMultisample;
	qboolean framebufferBlit;

	qboolean depthClamp;
	qboolean seamlessCubeMap;

	qboolean vertexArrayObject;
	qboolean directStateAccess;
} glRefConfig_t;

typedef struct backEndCounters_s {
	int		c_surfaces, c_shaders, c_vertexes, c_indexes, c_totalIndexes;
	float	c_overDraw;

	int		c_dlightVertexes;
	int		c_dlightIndexes;

	int		c_flareAdds;
	int		c_flareTests;
	int		c_flareRenders;

	int		msec;			// total msec for backend run
#ifdef USE_PMLIGHT
	int		c_lit_batches;
	int		c_lit_vertices;
	int		c_lit_indices;
	int		c_lit_indices_latecull_in;
	int		c_lit_indices_latecull_out;
	int		c_lit_vertices_lateculltest;
#endif
} backEndCounters_t;

typedef struct videoFrameCommand_s {
	int           commandId;
	int           width;
	int           height;
	byte          *captureBuffer;
	byte          *encodeBuffer;
	qboolean      motionJpeg;
} videoFrameCommand_t;

enum {
	SCREENSHOT_TGA = 1 << 0,
	SCREENSHOT_JPG = 1 << 1,
	SCREENSHOT_PNG = 1 << 2,
	SCREENSHOT_AVI = 1 << 3 // take video frame
};

// all state modified by the back end is seperated
// from the front end state
typedef struct backEndState_s {
	trRefdef_t			refdef;
	viewParms_t			viewParms;
	orientationr_t		ori;					// Can't use or as it is a c++ reserved word DREWS 2/2/2002
	backEndCounters_t	pc;
	qboolean			isHyperspace;
	trRefEntity_t		*currentEntity;
	qboolean			skyRenderedThisView;	// flag for drawing sun
	int					skyDrawCount;			// SKY-01: fullscreen sky draws this view (must be <= 1)
	qboolean			projection2D;			// if qtrue, drawstretchpic doesn't need to change modes
	int					space2D;				// space2D_t: which rectangle 640x480 maps onto
	float				space2DOffsetX;			// virtual units, for anchoring a block to an edge
	color4ub_t			color2D;
	qboolean			vertexes2D;				// shader needs to be finished
	trRefEntity_t		entity2D;				// currentEntity will point at this when doing 2D rendering

	int			screenshotMask;					// tga | jpg | bmp
	char		screenshotTGA[MAX_OSPATH];
	char		screenshotJPG[MAX_OSPATH];
	char		screenshotPNG[MAX_OSPATH];
	qboolean	screenShotTGAsilent;
	qboolean	screenShotJPGsilent;
	qboolean	screenShotPNGsilent;
	videoFrameCommand_t	vcmd;					// avi capture

	qboolean doneShadows;
	qboolean doneSurfaces;						// done any 3d surfaces already
	qboolean screenMapDone;
	qboolean doneBloom;
	qboolean doneTonemap;
	qboolean doneHdrStats;

	// Whether the tone curve already applied the overbright multiply this
	// frame. gamma.frag does it otherwise; exactly one of the two must, and
	// which one is a per-frame answer because r_toneMap needs no restart.
	qboolean doneOverbright;

	qboolean hasGlowSurfaces;					// renderdoc shows empty dglow pass, or passes with 2 or 3 surfaces. maybe use a min surf count instead?
	qboolean isGlowPass;

	qboolean hasRefractionSurfaces;
	qboolean refractionFill;

	// Set while the depth pre-pass sweep is running. The sweep is the ordinary
	// surface loop - same tessellation, same skinning, same deforms - with the
	// stage iterator asked to draw depth and nothing else, which is what makes
	// it impossible for the two passes to disagree about where a vertex is.
	qboolean depthPrepass;

	// Set once the scene depth has been resolved into a texture and the frame
	// resumed. Until it is, there is nothing behind a transparent surface that
	// can be asked about, and the fade has to stay off - a stale buffer would
	// fade this frame's smoke against last frame's walls.
	qboolean softParticlesReady;
	qboolean aoReady;

	// Set before the resolve when something still to be drawn in this view is
	// going to read the colour of the scene - a liquid surface refracting what
	// is behind it, today. The copy costs a full screen, so it is not taken on
	// every frame of every map that has no water in it; the surfaces are known
	// at that moment because the list is sorted and the rest of it can be
	// looked at.
	qboolean needSceneColor;
	qboolean sceneColorReady;	// vk_depth_resolve copied the colour in THIS view

	// Set while the shadow map is being filled. The same sweep as the depth
	// pre-pass, from somewhere else; both flags are on together, and the one
	// that decides which pipelines are used is depthPrepass.
	qboolean shadowPass;

	// THE ATLAS, SLOT BY SLOT, as it stands after this frame's one fill.
	//
	// This used to be three fields describing ONE light, because the atlas held
	// one: it was refilled per light inside the lighting pass, and whatever was
	// in it belonged to whoever was being drawn. That shape could not survive
	// the summed-lights path - there the lights are added up in a single
	// fragment shader and there is no "whoever is being drawn" - so the atlas
	// now holds up to MAX_SHADOW_LIGHTS of them, filled once, and every slot has
	// to describe itself.
	//
	// The far plane is the light's radius, and it is per slot because the
	// sampling and the debug view both have to undo the projection the fill
	// used - which is a different projection for a lamp with a reach of two
	// hundred and one with a reach of a thousand.
	float shadowSlotFar[MAX_SHADOW_LIGHTS];

	// How many slots this frame's fill actually wrote. Zero is the ordinary
	// answer on a map with no dynamic light in view, and it is what says
	// "sample nothing" rather than "sample whatever was here last frame".
	int shadowSlotCount;

	// AND HOW MANY OF THE SUN'S CASCADES ARE IN IT, cleared on every path
	// that leaves the fill early. Same reason as the count above: the atlas
	// still holds the previous frame's depth, and a shader that samples it
	// believing this frame filled it draws a shadow of the wrong shape in the
	// wrong place.
	int sunCascadeCount;
} backEndState_t;

typedef struct drawSurfsCommand_s drawSurfsCommand_t;

typedef struct convolveCubemapCommand_s {
	int			commandId;
	cubemap_t	*cubemap;
	int			cubemapId;
} convolveCubemapCommand_t;

/*
** trGlobals_t
**
** Most renderer globals are defined here.
** backend functions should never modify any of these fields,
** but may read fields that aren't dynamically modified
** by the frontend.
**
** Everything in here is assumed to die with the hunk: RE_HunkClear zeroes the
** whole struct on every map load, because that is how the pointers into the
** freed hunk get dropped. Adding a field that is NOT hunk-allocated - an image
** pool, a handle to something the GPU owns, a cache with its own tag - means
** adding it to the carry list in RE_HunkClear as well, or it leaks once per map
** and hands its indices out twice. See the sequence written down there.
*/

#define NUM_SCRATCH_IMAGES 32

typedef struct {
    image_t **items;
    uint32_t count;
    uint32_t capacity;
} image_pool_t;

typedef struct trGlobals_s {
	qboolean				registered;			// cleared at shutdown, set at beginRegistration
	qboolean				inited;				// cleared at shutdown, set at vk_create_window

	window_t	vidWindow;

	int						visCount;			// incremented every time a new vis cluster is entered
	int						frameCount;			// incremented every frame
	int						sceneCount;			// incremented every scene
	int						viewCount;			// incremented every view (twice a scene if portaled)
												// and every R_MarkFragments call
#ifdef USE_PMLIGHT
	int						lightCount;			// incremented for each dlight in the view
#endif
	int						frameSceneNum;		// zeroed at RE_BeginFrame

	qboolean				worldMapLoaded;
	qboolean				worldInternalLightmapping; // qtrue indicates lightmap atlasing
	qboolean				worldDeluxeMapping;
	qboolean				worldInternalDeluxeMapping;
	world_t					*world;
	char					worldDir[MAX_QPATH];// ie: maps/tim_dm2 (copy of world_t::name sans extension but still includes the path)

	const byte				*externalVisData;	// from RE_SetWorldVisData, shared with CM_Load

	image_t					*defaultImage;
	image_t					*scratchImage[NUM_SCRATCH_IMAGES];
	image_t					*fogImage;
	// The map's light grid as a 3D texture, or NULL when the map has none.
	// Built by R_CreateLightGridImage at load and thrown away with the world.
	image_t					*lightGridImage;
	vec3_t					lightGridImageOrigin;	// world position of texel (0,0,0)
	vec3_t					lightGridImageScale;	// world units -> [0,1] along each axis
	image_t					*dlightImage;	// inverse-square highlight for dlights
	image_t					*crosshairImage;	// a filled disc, generated; see R_CreateCrosshairImage
	image_t					*flareImage;
	image_t					*whiteImage;		// full of 0xff

	// The water surface, as two bands of one sea. See tools/watergen and the
	// note over R_LoadWaterImages: these are the field the liquid shader used to
	// compute from four sines, baked from an ocean spectrum instead.
	image_t					*waterSwellImage;
	image_t					*waterRippleImage;
	image_t					*blackImage;			
	image_t					*identityLightImage;// full of tr.identityLightByte
	// One black texel per face. Not behind VK_CUBEMAP any more: it started as
	// the stand-in for the PBR reflection probe, and it is now also what the
	// sky-cube binding on the uniform set points at on a map with no sky faces -
	// a path that has nothing to do with whether normal mapping is compiled in,
	// and a binding that is in every pipeline layout either way.
	image_t					*emptyCubemap;
	// The sky of the map that is loaded, gathered by R_BuildSkyCubemap, for
	// water to reflect. Never NULL - it is emptyCubemap when there is no sky -
	// and skyCubeIsMap is how the shader tells the two apart.
	image_t					*skyCubeImage;
	qboolean				skyCubeIsMap;

	shader_t				*defaultShader;
	shader_t				*whiteShader;
	shader_t				*cinematicShader;
	shader_t				*markerShader;	// carried by draw surfs that draw themselves
	shader_t				*dfwSkyShader;	// SKY-09: internal sky surface shader for FMT-03 worlds without skyParms
	shader_t				*distortionShader;
	shader_t				*projectionShadowShader;

	shader_t				*flareShader;
	shader_t				*sunShader;

	shader_t				*outlineShader;

	int						numLightmaps;
	image_t					**lightmaps;
	image_t					**deluxemaps;

	qboolean				hdrLighting;

	int						lightmapAtlasSize[2];
	int						lightmapsPerAtlasSide[2];

#ifdef VK_CUBEMAP
	int                     numCubemaps;
	cubemap_t               *cubemaps;
#endif

	trRefEntity_t			worldEntity;		// point currentEntity at this when rendering world
	model_t					*currentModel;

	viewParms_t				viewParms;

	float					identityLight;		// 1.0 / ( 1 << overbrightBits )
	int						identityLightByte;	// identityLight * 255
	// abs( r_overBrightBits ), clamped by the colour depth, AND NOTHING ELSE.
	//
	// The second half of the old comment - "but set to 0 if no hw gamma" -
	// stopped being true when PBR-40 took out s_gammatable and the dead
	// !deviceSupportsGamma branch with it. Nothing reads deviceSupportsGamma
	// on the way to this field any more; the gamma correction lives in
	// gamma.frag and the hardware ramp is only ever set to the identity, so
	// there is no longer a case where the ramp is the only tool and the
	// overbright has to be given up.
	//
	// Worth writing down because upstream is arriving at the same place from
	// the other side: JACoders/OpenJK PR #1349 (August 2026) adds overbright
	// EMULATION for devices with no hardware ramp. We do not need it - there
	// is no hardware-ramp path left to emulate.
	int						overbrightBits;

	orientationr_t			ori;				// for current entity

	trRefdef_t				refdef;

	int						viewCluster;
#ifdef USE_PMLIGHT
	dlight_t*				light;				// current light during R_RecursiveLightNode
#endif
	vec3_t					sunLight;			// from the sky shader for this level
	vec3_t					sunDirection;
	int						sunSurfaceLight;	// from the sky shader for this level
	vec3_t					sunAmbient;			// from the sky shader	(only used for John's terrain system)

	frontEndCounters_t		pc;
	int						frontEndMsec;		// not in pc due to clearing issue

	//
	// put large tables at the end, so most elements will be
	// within the +/32K indexed range on risc processors
	//
	model_t					*models[MAX_MOD_KNOWN];
	int						numModels;

	image_pool_t			images;

	world_t					bspModels[MAX_SUB_BSP];
	int						numBSPModels;
	// currentLevel used to be here and could not be: everything in tr is wiped
	// on every map load, so the counter that ages media by level was always
	// zero, and the model cache and the sound cache - which both compare
	// against it - never evicted anything. It lives in tr_init.cpp now. See
	// C_GetLevel and the note above RE_HunkClear.

	int						numVBOs;
	VBO_t					*vbos[4069];

	int						numIBOs;
	IBO_t					*ibos[4069];

#ifdef _G2_GORE
	VBO_t					*goreVBO;
	int						*goreVBOIndex;
	int						goreVBOCurrentIndex;
	IBO_t					*goreIBO;
	int						goreIBOCurrentIndex;
#endif

#ifdef USE_VBO_SS
	struct {
		vk_ss_group_t			groups[SS_MAX_GROUP];
		uint32_t				groups_count;
		IBO_t					*ibo;		// the quad; there is no vertex buffer - FIX-24
	} ss;
#endif

	// shader indexes from other modules will be looked up in tr.shaders[]
	// shader indexes from drawsurfs will be looked up in sortedShaders[]
	// lower indexed sortedShaders must be rendered first (opaque surfaces before translucent)
	int						numShaders;
	shader_t				*shaders[MAX_SHADERS];
	shader_t				*sortedShaders[MAX_SHADERS];

	int						numSkins;
	skin_t					*skins[MAX_SKINS];

	float					sinTable[FUNCTABLE_SIZE];
	float					squareTable[FUNCTABLE_SIZE];
	float					triangleTable[FUNCTABLE_SIZE];
	float					sawToothTable[FUNCTABLE_SIZE];
	float					inverseSawToothTable[FUNCTABLE_SIZE];
	float					fogTable[FOG_TABLE_SIZE];

	qboolean				mapLoading;

	// TRUE ONLY INSIDE R_BuildWorldVBO, and it exists because mapLoading is
	// not that. mapLoading is cleared four lines before the VBO is built - see
	// R_LoadWorldMap - so every question of the form "am I filling the world
	// buffer right now" answered with mapLoading answers it wrongly, and the
	// two that mattered are in RB_SurfaceGrid.
	qboolean				buildingVBO;

	// Whether the front end builds a caster list per light this frame. Decided
	// once, where the cvar and the device capability are both to hand, rather
	// than tested per surface: the list is walked in the inner loop of every
	// lit node in the world.
	qboolean				buildShadowLists;

	float					rangedFog;
	float					distanceCull;

	float					widthRatioCoef;

	int						dynamicGlowWidth;
	int						dynamicGlowHeight;

	int						needScreenMap;
	int						numDrawSurfCmds;
	drawSurfsCommand_t		*drawSurfCmd;
	int						lastRenderCommand;

	vec4_t					clearColor;
} trGlobals_t;

struct glconfigExt_t
{
	glconfig_t *glConfig;
	qboolean	doStencilShadowsInOneDrawcall;
	const char	*originalExtensionString;
};

extern backEndState_t	backEnd;
extern trGlobals_t		tr;
extern glconfig_t		glConfig;		// outside of TR since it shouldn't be cleared during ref re-init
extern glconfigExt_t	glConfigExt;
extern glstate_t		glState;		// outside of TR since it shouldn't be cleared during ref re-init
extern window_t	vidWindow;
extern glRefConfig_t	glRefConfig;

// Vulkan
extern glstatic_t	gls;
extern Vk_Instance	vk;					// shouldn't be cleared during ref re-init
extern Vk_World		vk_world;			// this data is cleared during ref re-init

//
// cvars
//
extern cvar_t	*r_verbose;				// used for verbose debug spew

extern cvar_t	*r_znear;				// near Z clip plane
extern cvar_t	*r_zproj;				// z distance of projection plane

extern cvar_t	*r_stencilbits;			// number of desired stencil bits
extern cvar_t	*r_depthbits;			// number of desired depth bits
extern cvar_t	*r_colorbits;			// number of desired color bits, only relevant for fullscreen
extern cvar_t	*r_stereo;				// desired pixelformat stereo flag
extern cvar_t	*r_texturebits;			// number of desired texture bits
										// 0 = use framebuffer depth
										// 16 = use 16-bit textures
										// 32 = use 32-bit textures
										// all else = error


extern cvar_t	*r_lodbias;				// push/pull LOD transitions
extern cvar_t	*r_lodscale;

										// "1" = glDrawElemet tristrips
										// "2" = glDrawElements triangles
										// "-1" = no drawing

extern cvar_t	*r_inGameVideo;				// controls whether in game video should be draw
extern cvar_t	*r_fastsky;				// controls whether sky should be cleared or drawn
extern cvar_t	*r_drawSun;				// controls drawing of sun quad
extern cvar_t	*r_dynamiclight;		// dynamic lights enabled/disabled
// rjr - removed for hacking

extern	cvar_t	*r_norefresh;			// bypasses the ref rendering
extern	cvar_t	*r_drawentities;		// disable/enable entity rendering
extern	cvar_t	*r_drawworld;			// disable/enable world rendering
extern	cvar_t	*r_drawfog;				// disable/enable fog rendering
extern	cvar_t	*r_volumetricFog;		// colour fog by the map's light grid
extern	cvar_t	*r_volumetricFogSamples;
extern	cvar_t	*r_volumetricFogScale;
extern	cvar_t	*r_speeds;				// various levels of information display
extern  cvar_t	*r_detailTextures;		// enables/disables detail texturing stages
extern	cvar_t	*r_novis;				// disable/enable usage of PVS
extern	cvar_t	*r_nocull;
extern	cvar_t	*r_facePlaneCull;		// enables culling of planar surfaces with back side test
extern	cvar_t	*r_cullRoofFaces;		//attempted smart method of culling out upwards facing surfaces on roofs for automap shots -rww
extern	cvar_t	*r_roofCullCeilDist;	//ceiling distance cull tolerance -rww
extern	cvar_t	*r_nocurves;
extern	cvar_t	*r_showcluster;

extern	cvar_t	*r_autoMap;				//automap renderside toggle for debugging -rww
extern	cvar_t	*r_autoMapDisable;

extern cvar_t	*r_surfaceSprites;
extern cvar_t	*r_surfaceWeather;

extern cvar_t	*r_windSpeed;
extern cvar_t	*r_windAngle;
extern cvar_t	*r_windGust;
extern cvar_t	*r_windDampFactor;
extern cvar_t	*r_windPointForce;
extern cvar_t	*r_windPointX;
extern cvar_t	*r_windPointY;

extern cvar_t	*r_mode;				// video mode
extern cvar_t	*r_fullscreen;
extern cvar_t	*r_noborder;			// disable border in windowed mode
extern cvar_t	*r_centerWindow;		// override vid_x/ypos and center the window
extern cvar_t	*r_gamma;
extern cvar_t	*r_displayRefresh;		// optional display refresh option
extern cvar_t	*r_ignorehwgamma;		// overrides hardware gamma capabilities

void		RE_SetLightStyle( int style, int color );

extern cvar_t	*r_neatsky;						// no mip and no picmip on skybox faces
extern cvar_t	*r_printShaders;				// dump every explicit shader as it is found
extern cvar_t	*r_debugStyle;					// light all but one lightmap style black
extern cvar_t	*r_vbo;							// world, ghoul2 and mdv geometry in vertex buffers
extern cvar_t	*r_ext_compressed_textures;		// these control use of specific extensions
extern cvar_t	*r_ext_texenv_op;
extern cvar_t	*r_ext_multitexture;
extern cvar_t	*r_ext_texture_env_add;
extern cvar_t	*r_ext_texture_filter_anisotropic;


extern cvar_t	*r_DynamicGlow;
extern cvar_t	*r_DynamicGlowAllStages;
extern cvar_t	*r_DynamicGlowIntensity;

extern cvar_t	*r_smartpicmip;
extern cvar_t	*r_imagePipe;
extern cvar_t	*r_imageThreads;
extern cvar_t	*r_lazyPipelines;

extern	cvar_t	*r_singleShader;		// make most world faces use default shader
extern	cvar_t	*r_colorMipLevels;		// development aid to see texture mip usage
extern	cvar_t	*r_picmip;				// controls picmip values
extern	cvar_t	*r_finish;
extern	cvar_t	*r_swapInterval;
extern	cvar_t	*r_markcount;
extern	cvar_t	*r_textureMode;
extern	cvar_t	*r_swapIntervalRenderer;
extern	cvar_t	*r_modeRenderer;
extern	cvar_t	*r_fullscreenRenderer;
extern	cvar_t	*r_customwidthRenderer;
extern	cvar_t	*r_customheightRenderer;
extern	cvar_t	*r_offsetFactor;
extern	cvar_t	*r_offsetUnits;

extern	cvar_t	*r_fullbright;			// avoid lightmap pass
extern	cvar_t	*r_lightmap;			// render lightmaps only
extern	cvar_t	*r_distanceCull;		// render lightmaps only
extern	cvar_t	*r_vertexLight;			// vertex lighting mode for better performance
extern	cvar_t	*r_uiFullScreen;		// ui is running fullscreen

extern	cvar_t	*r_showtris;			// enables wireframe rendering of the world
extern	cvar_t	*r_debugEntities;		// print what the game hands the renderer, once per shape
extern	cvar_t	*r_showsky;				// forces sky in front of all surfaces
extern	cvar_t	*r_dissolveType;		// -1 for the game's random pick, else a Dissolve_e
extern	cvar_t	*r_dissolveFreeze;		// -1 runs the wipe, 0..100 holds it there
extern	cvar_t	*r_depthPrepass;		// lay down opaque depth before shading
extern	cvar_t	*r_softParticles;		// fade transparent surfaces near solid geometry
extern	cvar_t	*r_softParticleScale;	// fade distance, in world units
extern	cvar_t	*r_softParticleNear;	// fade-out distance in front of the camera
extern	cvar_t	*r_liquids;				// shade water, slime and lava faces as liquid surfaces
extern	cvar_t	*r_liquidWaveScale;		// how many units across one wave is
extern	cvar_t	*r_liquidWaveSpeed;		// how fast the waves travel
extern	cvar_t	*r_liquidNormalScale;	// how steep the procedural normal is
extern	cvar_t	*r_liquidFresnel;		// how much of the surface turns to reflection at a grazing angle
extern	cvar_t	*r_liquidClarity;		// how far light gets through the body, in units
extern	cvar_t	*r_liquidFoam;			// width of the foam band at the shore, in units
extern	cvar_t	*r_liquidRefract;
extern	cvar_t	*r_liquidBlur;		// how far a liquid blurs what is behind it
extern	cvar_t	*r_liquidEdge;		// over how many units a liquid fades in at the shore		// how far a liquid surface bends what is behind it
extern	cvar_t	*r_liquidCaustic;		// how much of the caustic web is applied
extern	cvar_t	*r_liquidSkyReflect;	// how much of the map's sky a liquid reflects
extern	cvar_t	*r_liquidSsr;			// how much of the scene a liquid reflects back
extern	cvar_t	*r_weldModelNormals;	// share one normal between coincident model vertexes
extern	cvar_t	*r_weldModelNormalsAngle;	// how wide a join still counts as smooth
extern	cvar_t	*r_shownormals;			// draws wireframe normals
extern	cvar_t	*r_clear;				// force screen clear every frame

extern	cvar_t	*r_shadows;				// 0 none, 1 blob mark. 2 and 3 were the stencil techniques
extern	cvar_t	*r_flares;				// light flares
//extern	cvar_t	*r_flareSize;			// light flare size
//extern cvar_t	*r_flareFade;
//extern cvar_t	*r_flareCoeff;			// coefficient for the flare intensity falloff function. 


extern	cvar_t	*r_lockpvs;
extern	cvar_t	*r_noportals;
extern	cvar_t	*r_portalOnly;

extern	cvar_t	*r_subdivisions;
extern	cvar_t	*r_lodCurveError;
extern	cvar_t	*r_skipBackEnd;


extern	cvar_t	*r_overBrightBits;
extern	cvar_t	*r_mapOverBrightBits;

extern	cvar_t	*r_debugSurface;
extern	cvar_t	*r_simpleMipMaps;

extern	cvar_t	*r_showImages;
extern	cvar_t	*r_keepImages;
extern	cvar_t	*r_keepImagesMB;
extern	cvar_t	*r_nullGpu;
extern	cvar_t	*r_debugSort;

extern	cvar_t	*r_marksOnTriangleMeshes;

extern	cvar_t	*cl_ratioFix;
extern cvar_t	*r_patchStitching;

// Vulkan
extern cvar_t	*r_defaultImage;
extern cvar_t	*r_device;
extern cvar_t	*r_ext_multisample;
extern cvar_t	*r_ext_supersample;
extern cvar_t	*r_ext_alpha_to_coverage;
extern cvar_t	*r_hdr;
extern cvar_t	*r_mapGreyScale;
extern cvar_t	*r_ext_max_anisotropy;
extern cvar_t	*r_greyscale;
extern cvar_t	*r_dither;
extern cvar_t	*r_presentBits;
extern cvar_t	*r_bloom;
extern cvar_t	*r_bloom_threshold;
extern cvar_t	*r_bloom_intensity;
extern cvar_t	*r_bloom_threshold_mode;
extern cvar_t	*r_bloom_modulate;
extern cvar_t	*r_renderWidth;
extern cvar_t	*r_renderHeight;
extern cvar_t	*r_renderScale;
#ifdef HDR_DELUXE_LIGHTMAP
extern cvar_t	*r_deluxeMapping;
extern cvar_t	*r_deluxeSpecular;
#endif
extern cvar_t	*r_debugView;			// draw one term of the lighting; "debugview" lists them
extern cvar_t	*r_skyCubemap;			// gather the sky faces into a cubemap
#ifdef VK_DLIGHT_GPU
extern cvar_t	*r_dlightMethod;		// 0 - CPU, 1 - GPU
#endif
#ifdef USE_PMLIGHT
extern cvar_t	*r_dlightMode;			// 0 - vq3, 1 - pmlight
extern cvar_t	*r_uploadQueue;			// latched; read into vk.useUploadQueue
extern cvar_t	*r_fakeLightVolumes;	// draw the hand-built light beams retail maps carry
extern cvar_t	*r_shadowMapSize;		// latched; one side of vk.shadowMap in pixels
extern cvar_t	*r_shadowMapLights;		// how many lights the atlas holds at once
extern cvar_t	*r_headlightColor;		// the camera light's colour, three numbers
extern cvar_t	*r_dlightFalloff;		// 0 id Tech 3, 1 inverse square with a window
extern cvar_t	*r_clusteredLights;	// per-cluster light culling; must not change the picture
extern cvar_t	*r_sunLightWorld;		// the map's own sun, added to world surfaces at runtime
extern cvar_t	*r_ambientOcclusion;
extern cvar_t	*r_aoRadius;
extern cvar_t	*r_aoStrength;
extern cvar_t	*r_aoAmount;
extern cvar_t	*r_aoSlices;
extern cvar_t	*r_aoSteps;
extern cvar_t	*r_aoHalf;			// compute the term at half the width and height
extern cvar_t	*r_aoDebug;
extern cvar_t	*r_shadowMap;			// fill the map from each dynamic light
extern cvar_t	*r_shadowMapDebug;		// draw the map in the corner of the frame
extern cvar_t	*r_shadowMapBias;		// world units, not clip depth
extern cvar_t	*r_shadowMapPCF;		// filter radius in shadow map texels
extern cvar_t	*r_shadowMapNormalOffset;
extern cvar_t	*r_sunShadow;			// give the sun a block of the atlas (latched)
extern cvar_t	*r_sunShadowCascades;	// how many slices of the view it cuts
extern cvar_t	*r_sunShadowLambda;		// where the cuts fall, uniform 0 to logarithmic 1
extern cvar_t	*r_sunShadowRange;		// how far out the cascades reach, in world units
extern cvar_t	*r_sunShadowPad;		// how far behind the volume a caster still counts
extern cvar_t	*r_headlight;			// a dynamic light at the camera
extern cvar_t	*r_headlightRadius;
extern cvar_t	*r_headlightOffset;
extern cvar_t	*r_toneMap;				// the curve between scene and interface; see tonemap.frag
extern cvar_t	*r_toneMapExposure;
extern cvar_t	*r_hdrStats;
extern cvar_t	*r_autoExposure;
extern cvar_t	*r_autoExposureKey;
extern cvar_t	*r_autoExposureSpeed;
extern cvar_t	*r_autoExposureMin;
extern cvar_t	*r_autoExposureMax;
extern cvar_t	*r_dlightScale;			// 0.1 - 1.0
extern cvar_t	*r_dlightIntensity;		// 0.1 - 1.0
#endif
extern cvar_t	*r_dlightSaturation;	// 0.0 - 1.0
extern cvar_t	*r_roundImagesDown;
extern cvar_t	*r_nomip;				// apply picmip only on worldspawn textures
#ifdef USE_VK_PBR
extern cvar_t	*r_refraction;
extern cvar_t	*r_refractionScale;
extern cvar_t	*r_refractionChromatic;

// The four refraction knobs the client writes to through the export table. They
// are read when a refracting surface is drawn; see tr_sp_exports.cpp.
extern float	tr_distortionAlpha;
extern float	tr_distortionStretch;
extern qboolean	tr_distortionPrePost;
extern qboolean	tr_distortionNegate;
extern cvar_t	*r_baseNormalX;
extern cvar_t	*r_baseNormalY;
extern cvar_t	*r_baseParallax;
extern cvar_t	*r_baseSpecular;
#ifdef VK_CUBEMAP
extern cvar_t	*r_cubeMapping;
#endif
#endif

/*
Ghoul2 Insert Start
*/
#ifdef _DEBUG
#endif

extern	cvar_t	*r_noServerGhoul2;
/*
Ghoul2 Insert End
*/
//====================================================================

void		R_RenderView( const viewParms_t *parms );
void		R_AddMD3Surfaces( trRefEntity_t *ent, int entityNum );
void		RE_GetModelBounds( refEntity_t *refEnt, vec3_t bounds1, vec3_t bounds2 );
void		R_AddPolygonSurfaces( const trRefdef_t *refdef );
void		R_DecomposeSort( uint32_t sort, int *entityNum, shader_t **shader, int *cubemap );
uint32_t	R_CreateSortKey(int entityNum, int sortedShaderIndex, int cubemapIndex, int postRender);

void		R_AddDrawSurf( surfaceType_t *surface, int entityNum, shader_t *shader, int fogIndex, int cubemap );
#ifdef USE_PMLIGHT
void		R_DecomposeLitSort( unsigned sort, int* entityNum, shader_t** shader );
void		R_AddLitSurf( surfaceType_t* surface, int entityNum, shader_t* shader, int fogIndex );
void		R_AddShadowSurf( surfaceType_t* surface, int entityNum, shader_t* shader, int fogIndex );

// Two-dimensional meshes, in tr_mesh2d.cpp.
qhandle_t	RE_CreateRawImage( const char *name, const byte *rgba, int width, int height );
qboolean	RE_UpdateRawImage( qhandle_t hShader, const byte *rgba, int width, int height );
void		RE_Draw2DGeometry( const r2dVertex_t *verts, int numVerts,
				const unsigned short *indexes, int numIndexes,
				qhandle_t hShader, float offsetX, float offsetY );
const void	*RB_Mesh2D( const void *data );
#endif

shader_t		*GeneratePermanentShader( void );

#define	CULL_IN		0		// completely unclipped
#define	CULL_CLIP	1		// clipped by one or more planes
#define	CULL_OUT	2		// completely outside the clipping planes
void		R_LocalPointToWorld ( const vec3_t local, vec3_t world );
void		R_WorldNormalToEntity ( const vec3_t localVec, vec3_t world );
int			R_CullLocalBox ( const vec3_t bounds[2]);
int			R_CullPointAndRadius( const vec3_t origin, float radius );
int			R_CullLocalPointAndRadius( const vec3_t origin, float radius );
int			R_CullDlight( const dlight_t* dl );

void		R_RotateForEntity( const trRefEntity_t *ent, const viewParms_t *viewParms, orientationr_t *ori );
void		R_ShadowFaceBasis( int face, vec3_t forward, vec3_t left, vec3_t up );
void		R_SetupShadowMatrices( const vec3_t origin, int face, float radius,
				float *viewMatrix, float *projectionMatrix );

// The light's near plane. One number in one place, because the fill uses it to
// build the projection and the sampling uses it to undo one; two copies of it
// would be a shadow offset by an amount nobody could account for.
#define SHADOW_MAP_ZNEAR	4.0f

void		RE_StretchRaw ( int x, int y, int w, int h, int cols, int rows, const byte *data, int client, qboolean dirty );
void		RE_UploadCinematic( int cols, int rows, const byte *data, int client, qboolean dirty );

void		RE_BeginRegistration( glconfig_t *glconfig );
void		R_ColorShiftLightingBytes( const byte in[4], byte out[4], qboolean hasAlpha ); //rwwRMG - added
void		RE_LoadWorldMap( const char *mapname );

void		RE_SetWorldVisData( const byte *vis );

qhandle_t	RE_RegisterServerModel( const char *name );
qhandle_t	RE_RegisterModel( const char *name );
qhandle_t	RE_RegisterSkin( const char *name );

qboolean	R_GetEntityToken( char *buffer, int size );

model_t		*R_AllocModel( void );

void    	R_Init( void );

image_t		*R_FindImageFile( const char *name, imgFlags_t flags, uint32_t type );
void		R_LoadWaterImages( void );
image_t		*R_CreateImage( const char *name, byte *pic, int width, int height, imgFlags_t flags, int format, uint32_t type );
// The two halves of R_CreateImage, for callers that need something to happen
// between them - LOAD-01. R_AllocImage touches no Vulkan object at all.
image_t		*R_AllocImage( const char *name, int width, int height, imgFlags_t flags, int format, uint32_t type );
void		R_FillImage( image_t *image, byte *pic );
image_t		*R_CreateImage3D( const char *name, byte *pic, int width, int height, int depth );
#ifdef USE_VK_PBR
qboolean	vk_create_phyisical_texture( shaderStage_t *stage, const char *name, imgFlags_t flags );
qboolean	vk_create_normal_texture( shaderStage_t *stage, const char *name, imgFlags_t flags );
#endif

textureMode_t *GetTextureMode( const char *name );
qboolean	R_GetModeInfo( int *width, int *height, int mode );

void		R_SetColorMappings( void );
void		R_Set2DRatio( void );

void		R_ImageList_f( void );
void		R_SkinList_f( void );
void		R_FontList_f( void );

void		R_InitFogTable( void );
float		R_FogFactor( float s, float t );
void		R_InitImages( void );

// What survives a map change, and what has to be built again - LOAD-07. See the
// note above R_DropGeneratedImages.
void		R_ImageUnhash( const image_t *image );
qboolean	R_ImageIsGenerated( const image_t *image );
void		R_DropGeneratedImages( void );
void		R_RestoreKeptImages( void );
extern int	tr_imagesKept;
extern int	tr_imagesDropped;
extern qboolean	tr_imagesCarried;
extern int	tr_imagesEvicted;
extern int	tr_mapLoadCount;
void		R_ImageTouched( image_t *image );
int			R_ImageEstimatedBytes( const image_t *image );
float		R_SumOfUsedImages( qboolean bUseFormat );
void		R_InitSkins( void );
skin_t		*R_GetSkinByHandle( qhandle_t hSkin );
const void	*RB_TakeVideoFrameCmd( const void *data );
float		R_ClampDenorm( float v );

//
// tr_shader.c
//
extern	const int	lightmapsNone[MAXLIGHTMAPS];
extern	const int	lightmaps2d[MAXLIGHTMAPS];
extern	const int	lightmapsVertex[MAXLIGHTMAPS];
extern	const int	lightmapsFullBright[MAXLIGHTMAPS];
extern	const byte	stylesDefault[MAXLIGHTMAPS];

qhandle_t	RE_RegisterShaderLightMap( const char *name, const int *lightmapIndex, const byte *styles ) ;
qhandle_t	RE_RegisterShader( const char *name );
qhandle_t	RE_RegisterShaderNoMip( const char *name );
const char	*RE_ShaderNameFromIndex(int index);

shader_t	*R_FindShader( const char *name, const int *lightmapIndexes, const byte *styles, qboolean mipRawImage );

// What finding a shader costs, and which half of it is pictures - LOAD-05.
// See the note above R_FindShader.
void		R_ShaderCostReport( void );

// What registering a model costs, split four ways - see the note in
// tr_cache.cpp above FindFile.
void		R_ModelCostReport( void );
shader_t	*R_GetShaderByHandle( qhandle_t hShader );
qboolean	R_GetShaderImageSize( qhandle_t hShader, int *width, int *height );
shader_t	*R_FindShaderByName( const char *name );
shader_t	*FinishShader( void );

void		R_InitShaders( qboolean server );
void		R_ShaderList_f( void );
void		R_RemapShader( const char *oldShader, const char *newShader, const char *timeOffset );
void		R_CreateDefaultShadingCmds( image_t *image );

//
// tr_surface.c
//
#ifdef USE_VBO_GRID
void		RB_SurfaceGridEstimate(srfGridMesh_t *cv, int *numVertexes, int *numIndexes);
#endif

/*
====================================================================

TESSELATOR/SHADER DECLARATIONS

====================================================================
*/
typedef byte color4ub_t[4];

typedef struct stageVars
{
	color4ub_t	colors[NUM_TEXTURE_BUNDLES][SHADER_MAX_VERTEXES];
	vec2_t		texcoords[NUM_TEXTURE_BUNDLES][SHADER_MAX_VERTEXES];
    vec2_t      *texcoordPtr[NUM_TEXTURE_BUNDLES];
} stageVars_t;

#define	NUM_TEX_COORDS		( MAXLIGHTMAPS + 2 )

#define MAX_MULTIDRAW_PRIMITIVES	16384

struct shaderCommands_s
{
	glIndex_t		indexes[SHADER_MAX_INDEXES]						QALIGN(16);
	vec4_t			xyz[SHADER_MAX_VERTEXES*2]						QALIGN(16);
	vec4_t			normal[SHADER_MAX_VERTEXES]						QALIGN(16);
	vec4_t			qtangent[SHADER_MAX_VERTEXES]					QALIGN(16);
	vec4_t			lightdir[SHADER_MAX_VERTEXES]					QALIGN(16);
	vec2_t			texCoords[NUM_TEX_COORDS][SHADER_MAX_VERTEXES]	QALIGN(16);
	vec2_t			texCoords00[SHADER_MAX_VERTEXES]				QALIGN(16);
	color4ub_t		vertexColors[SHADER_MAX_VERTEXES]				QALIGN(16);
	byte			vertexAlphas[SHADER_MAX_VERTEXES][4];			QALIGN(16) //rwwRMG - added support
	stageVars_t		svars QALIGN(16);

#ifdef USE_VBO
	surfaceType_t	surfType;
	int				vbo_world_index; // world item index
	VBO_t			*vbo_model; // ghoul2/mdv item index
	IBO_t			*ibo_model; // ghoul2/mdv item index
	int				vboStage;
	qboolean		allowVBO;
	
#endif

	shader_t		*shader;
	float			shaderTime;
	int				fogNum;
	bool			entityMergable;
	int				cubemapIndex;
	int				numIndexes;
	int				numVertexes;

	glIndex_t	minIndex;
	glIndex_t	maxIndex;

	int			multiDrawPrimitives;
	GLsizei		multiDrawNumIndexes[MAX_MULTIDRAW_PRIMITIVES];
	glIndex_t	*multiDrawFirstIndex[MAX_MULTIDRAW_PRIMITIVES];
	glIndex_t	*multiDrawLastIndex[MAX_MULTIDRAW_PRIMITIVES];
	glIndex_t	multiDrawMinIndex[MAX_MULTIDRAW_PRIMITIVES];
	glIndex_t	multiDrawMaxIndex[MAX_MULTIDRAW_PRIMITIVES];

#ifdef USE_PMLIGHT
	const dlight_t	*light;
	qboolean		dlightPass;
	qboolean		dlightUpdateParams;
#endif

	Vk_Depth_Range	depthRange;

	// info extracted from current shader
	int				numPasses;

	shaderStage_t	**xstages;

	int				registration;

	qboolean		SSInitializedWind;

	//rww - doing a fade, don't compute shader color/alpha overrides
	bool			fading;
};

#ifdef _MSC_VER
	typedef __declspec(align(16)) shaderCommands_s	shaderCommands_t;
#else
	typedef struct shaderCommands_s  shaderCommands_t;
#endif

extern	shaderCommands_t	tess;
extern	color4ub_t			styleColors[MAX_LIGHT_STYLES];

void RB_BeginSurface( shader_t *shader, int fogNum, int cubemapIndex );
void RB_EndSurface( void );
void RB_CheckOverflow( int verts, int indexes );
#define RB_CHECKOVERFLOW( v , i ) if ( tess.numVertexes + ( v ) >= SHADER_MAX_VERTEXES || tess.numIndexes + ( i ) >= SHADER_MAX_INDEXES ) {RB_CheckOverflow( v , i );}

void RB_StageIteratorGeneric( void );
void RB_StageIteratorSky( void );
void RB_StageIteratorBackdrop( void );

void RB_AddQuadStamp( const vec3_t origin, const vec3_t left, const vec3_t up, color4ub_t color );
void RB_AddQuadStampExt( const vec3_t origin, const vec3_t left, const vec3_t up, color4ub_t color, float s1, float t1, float s2, float t2 );
void RB_AddQuadStamp2( float x, float y, float w, float h, float s1, float t1, float s2, float t2, color4ub_t color );

/*
============================================================

WORLD MAP

============================================================
*/
void R_AddBrushModelSurfaces( trRefEntity_t *ent, int entityNum );
void R_AddWorldSurfaces( viewParms_t *viewParms, trRefdef_t *refdef );
qboolean R_inPVS( const vec3_t p1, const vec3_t p2, byte *mask );

// Ported from rd-vanilla, and reached through the export table rather than by
// the rest of the renderer.
int			RE_GetAnimationCFG( const char *psCFGFilename, char *psDest, int iDestSize );
qboolean	RE_GetLighting( const vec3_t origin, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir );
void		RE_HunkClearBegin( void );
void		RE_HunkClear( void );


/*
============================================================

FLARES

============================================================
*/
void R_ClearFlares( void );

void RB_AddFlare( void *surface, int fogNum, vec3_t point, vec3_t color, vec3_t normal );
void RB_AddDlightFlares( void );
void RB_RenderFlares ( void );

/*
============================================================

LIGHTS

============================================================
*/

void R_DlightBmodel( bmodel_t *bmodel, bool NoLight );
void R_SetupEntityLighting( const trRefdef_t *refdef, trRefEntity_t *ent );
void R_TransformDlights( int count, dlight_t *dl, orientationr_t *ori );
int R_LightForPoint( vec3_t point, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir );
int R_LightDirForPoint( vec3_t point, vec3_t lightDir, vec3_t normal, world_t &world );
int R_CubemapForPoint( const vec3_t point );
/*
============================================================

SHADOWS

============================================================
*/
// Both stencil shadow entry points are gone, and so is tr_shadows.cpp.
// RB_ProjectionShadowDeform stays: `deformVertexes projectionShadow` is a
// material keyword any map can carry, and a keyword the parser accepts and the
// back end ignores is worse than one that does something.
void RB_ProjectionShadowDeform( void );

/*
============================================================

SKIES

============================================================
*/
void R_InitSkyTexCoords( float heightCloud );
image_t		*R_BuildSkyCubemap( const char *baseName );
image_t		*R_BuildGradientSkyCubemap( const char *name, const float zenith[3],
				const float horizon[3], const float sunDir[3], const float sunColor[3] );
void		R_SkyBuildCubemap( struct shader_s *sh, const char *baseName );
image_t		*R_BuildBackdropCubemap( const char *baseName );
void RB_DrawSun( float scale, shader_t* shader );
/*
============================================================

CURVE TESSELATION

============================================================
*/

srfGridMesh_t	*R_SubdividePatchToGrid( int width, int height, srfVert_t points[MAX_PATCH_SIZE * MAX_PATCH_SIZE] );
srfGridMesh_t	*R_GridInsertColumn( srfGridMesh_t *grid, int column, int row, vec3_t point, float loderror );
srfGridMesh_t	*R_GridInsertRow( srfGridMesh_t *grid, int row, int column, vec3_t point, float loderror );
void			R_FreeSurfaceGridMesh( srfGridMesh_t *grid );

/*
Ghoul2 Insert Start
*/
float ProjectRadius( float r, vec3_t location );
/*
Ghoul2 Insert End
*/

/*
============================================================

MARKERS, POLYGON PROJECTION ON WORLD POLYGONS

============================================================
*/
int R_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection, int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer );

/*
============================================================

SCENE GENERATION

============================================================
*/
void R_InitNextFrame( void );

void RE_ClearScene( void );
void RE_AddRefEntityToScene( const refEntity_t *ent );
void RE_AddPolyToScene( qhandle_t hShader , int numVerts, const polyVert_t *verts, int num );
void RE_AddLightToScene( const vec3_t org, float intensity, float r, float g, float b );
void RE_RenderScene( const refdef_t *fd );
void RE_BeginScene( const refdef_t *fd );
void RE_EndScene( void );

/*
=============================================================

ANIMATED MODELS

=============================================================
*/

/*
Ghoul2 Insert Start
*/
class CRenderableSurface
{
public:
#ifdef _G2_GORE
	int				ident;
#else
	const int		ident;				// ident of this surface - required so the materials renderer knows what sort of surface this refers to
#endif
	CBoneCache 		*boneCache;
#ifdef USE_VBO_GHOUL2
	mdxmVBOMesh_t	*vboMesh;
#endif
	mdxmSurface_t	*surfaceData;		// pointer to surface data loaded into file - only used by client renderer DO NOT USE IN GAME SIDE - if there is a vid restart this will be out of wack on the game
#ifdef _G2_GORE
	///float			*alternateTex;		// alternate texture coordinates.
	srfG2GoreSurface_t *alternateTex;		// alternate texture coordinates.
	void			*goreChain;

	float			scale;
	float			fade;
	float			impactTime;			// this is a number between 0 and 1 that dictates the progression of the bullet impact
#endif

#ifdef _G2_GORE
	CRenderableSurface& operator= ( const CRenderableSurface& src )
	{
		ident			= src.ident;
		boneCache		= src.boneCache;
		surfaceData		= src.surfaceData;
#ifdef _G2_GORE
		alternateTex	= src.alternateTex;
		goreChain		= src.goreChain;
#endif
#ifdef USE_VBO_GHOUL2
		vboMesh			= src.vboMesh;
#endif
		return *this;
	}
#endif

CRenderableSurface():
	ident( SF_MDX ),
	boneCache( nullptr ),
#ifdef USE_VBO_GHOUL2
	vboMesh( nullptr ),
#endif
#ifdef _G2_GORE
	surfaceData( nullptr ),
	alternateTex( nullptr ),
	goreChain( nullptr )
#else
	surfaceData( 0 )
#endif
	{}

#ifdef _G2_GORE
	void Init()
	{
		ident			= SF_MDX;
		boneCache		= nullptr;
		surfaceData		= nullptr;
#ifdef _G2_GORE
		alternateTex	= nullptr;
		goreChain		= nullptr;
#endif
#ifdef USE_VBO_GHOUL2
		vboMesh			= nullptr;
#endif
	}
#endif
};

void	R_AddGhoulSurfaces( trRefEntity_t *ent, int entityNum );
void	RB_SurfaceGhoul( CRenderableSurface *surface );
/*
Ghoul2 Insert End
*/
/*
=============================================================
=============================================================
*/
void	R_TransformModelToClip( const vec3_t src, const float *modelViewMatrix, const float *projectionMatrix,
							vec4_t eye, vec4_t dst );
void	R_TransformClipToWindow( const vec4_t clip, const viewParms_t *view, vec4_t normalized, vec4_t window );

#ifdef USE_VBO_GHOUL2
qboolean ShaderRequiresCPUDeforms( const shader_t *shader );
#endif
void	RB_DeformTessGeometry( void );
void	RB_CalcEnvironmentTexCoords( float *dstTexCoords );
void	RB_CalcFogTexCoords( float *dstTexCoords );
void	RB_CalcScrollTexCoords( const float scroll[2], float *srcTexCoords, float *dstTexCoords );
void	RB_CalcRotateTexCoords( float rotSpeed, float *srcTexCoords, float *dstTexCoords );
void	RB_CalcScaleTexCoords( const float scale[2], float *srcTexCoords, float *dstTexCoords );
void	RB_CalcTurbulentTexCoords( const waveForm_t *wf, float *srcTexCoords, float *dstTexCoords );
void	RB_CalcTransformTexCoords( const texModInfo_t *tmi, float *srcTexCoords, float *dstTexCoords );
void	RB_CalcStretchTexCoords( const waveForm_t* wf, float* srcTexCoords, float* dstTexCoords );
void	RB_CalcModulateColorsByFog( unsigned char *dstColors );
void	RB_CalcModulateAlphasByFog( unsigned char *dstColors );
void	RB_CalcModulateRGBAsByFog( unsigned char *dstColors );
void	RB_CalcWaveAlpha( const waveForm_t *wf, unsigned char *dstColors );
void	RB_CalcWaveColor( const waveForm_t *wf, unsigned char *dstColors );
float	RB_CalcWaveAlphaSingle( const waveForm_t *wf );
float	RB_CalcWaveColorSingle( const waveForm_t *wf );
void	RB_CalcAlphaFromEntity( unsigned char *dstColors );
void	RB_CalcAlphaFromOneMinusEntity( unsigned char *dstColors );
void	RB_CalcColorFromEntity( unsigned char *dstColors );
void	RB_CalcColorFromOneMinusEntity( unsigned char *dstColors );
void	RB_CalcSpecularAlpha( unsigned char *alphas );
void	RB_CalcDisintegrateColors( unsigned char *colors );
void	RB_CalcDiffuseColor( unsigned char *colors );
void	RB_CalcDiffuseEntityColor( unsigned char *colors );
void	RB_CalcDisintegrateVertDeform( void );

void	RB_CalcScaleTexMatrix( const float scale[2], float *matrix );
void	RB_CalcScrollTexMatrix( const float scrollSpeed[2], float *matrix );
void	RB_CalcRotateTexMatrix( float degsPerSecond, float *matrix );
void	RB_CalcTurbulentFactors( const waveForm_t *wf, float *amplitude, float *now );
void	RB_CalcTransformTexMatrix( const texModInfo_t *tmi, float *matrix  );
void	RB_CalcStretchTexMatrix( const waveForm_t *wf, float *matrix );
/*
=============================================================

RENDERER BACK END FUNCTIONS

=============================================================
*/
void RB_ExecuteRenderCommands( const void *data );

/*
=============================================================

RENDERER BACK END COMMAND QUEUE

=============================================================
*/
#define	MAX_RENDER_COMMANDS	0x80000

typedef struct renderCommandList_s {
	byte		cmds[MAX_RENDER_COMMANDS];
	int			used;
} renderCommandList_t;

typedef struct setColorCommand_s {
	int			commandId;
	float		color[4];
} setColorCommand_t;

typedef struct drawBufferCommand_s {
	int			commandId;
	int			buffer;
} drawBufferCommand_t;

typedef struct subImageCommand_s {
	int			commandId;
	image_t		*image;
	int			width;
	int			height;
	void		*data;
} subImageCommand_t;

typedef struct swapBuffersCommand_s {
	int			commandId;
} swapBuffersCommand_t;

typedef struct endFrameCommand_s {
	int			commandId;
	int			buffer;
} endFrameCommand_t;

typedef struct stretchPicCommand_s {
	int			commandId;
	shader_t	*shader;
	float		x, y;
	float		w, h;
	float		s1, t1;
	float		s2, t2;
} stretchPicCommand_t;

// A two-dimensional mesh, with its vertices and indices in the command buffer
// immediately after it rather than behind a pointer. Variable-length commands
// are what R_GetCommandBuffer's byte count is for, and a pointer into caller
// memory would be read a frame later, on the other thread, after the caller had
// freed it.
typedef struct mesh2DCommand_s {
	int			commandId;
	shader_t	*shader;
	float		offsetX, offsetY;
	int			numVerts;
	int			numIndexes;
	// r2dVertex_t[numVerts] then unsigned short[numIndexes] follow, padded.
} mesh2DCommand_t;

typedef struct rotatePicCommand_s {
	int			commandId;
	shader_t	*shader;
	float		x, y;
	float		w, h;
	float		s1, t1;
	float		s2, t2;
	float		a;
} rotatePicCommand_t;

// Single-player only: one frame of the screen wipe. The percentage is worked out
// on the front end so the back end does not have to know about the clock.
typedef struct dissolveCommand_s {
	int			commandId;
	int			percentage;
} dissolveCommand_t;

// Which rectangle of the window the 640x480 virtual screen is mapped onto.
//
// It used to be the whole of it, always, which is a stretch: 4:3 content on a
// 16:9 panel is eleven per cent wider than it was drawn, on 21:9 it is
// seventy-eight, and on 32:9 it is a smear. Two answers are wanted and they are
// wanted for different things.
//
// SPACE2D_FRAME is for anything composed as a picture - menus, the loading
// screen, cutscene overlays. The virtual screen keeps its own shape, is scaled
// to fit and centred, and what is left over at the sides or top is a bar. It
// never distorts.
//
// SPACE2D_SCREEN is for the head-up display, which is not a picture but a set
// of things pinned to the corners of the monitor the player actually has. The
// height stays 480 virtual units and the width becomes 480 times the real
// aspect, so x runs from 0 to more than 640 on a wide screen and an element
// placed against the right edge is against the right edge.
typedef enum {
	SPACE2D_FRAME = 0,
	SPACE2D_SCREEN
} space2D_t;

typedef struct space2DCommand_s {
	int			commandId;
	int			space;
	// Virtual units to shift everything drawn after this by, horizontally.
	//
	// This is what anchors a block of interface to the right-hand edge without
	// anything inside the block knowing: the head-up display's right half is a
	// menu painted from a .menu file, laid out in absolute coordinates by code
	// that takes no offset, and moving it any other way would mean teaching the
	// whole menu system about anchors. Shifting the space it is drawn in costs
	// two numbers in a matrix.
	float		offsetX;
} space2DCommand_t;

// Single-player only. Coordinates are the 640x480 virtual screen, like every
// other 2D coordinate the client hands the renderer; a negative x means "the
// whole screen again".
typedef struct scissorCommand_s {
	int			commandId;
	float		x, y;
	float		w, h;
} scissorCommand_t;

typedef struct drawSurfsCommand_s {
	int			commandId;
	trRefdef_t	refdef;
	viewParms_t	viewParms;
	drawSurf_t	*drawSurfs;
	int			numDrawSurfs;
} drawSurfsCommand_t;

typedef struct
{
	int			commandId;
} clearColorCommand_t;


typedef enum {
	RC_END_OF_LIST = 0,
	RC_SET_COLOR,
	RC_STRETCH_PIC,
	RC_MESH_2D,
	RC_SCISSOR,
	RC_2D_SPACE,
	RC_DISSOLVE,
	RC_ROTATE_PIC,
	RC_ROTATE_PIC2,
	RC_DRAW_SURFS,
	RC_DRAW_BUFFER,
	RC_SWAP_BUFFERS,
	RC_WORLD_EFFECTS,
	RC_AUTO_MAP,
	RC_VIDEOFRAME,
	RC_CLEARCOLOR,
	RC_CONVOLVECUBEMAP
} renderCommand_t;

enum DrawCommandType
{
	DRAW_COMMAND_MULTI_INDEXED,
	DRAW_COMMAND_INDEXED,
	DRAW_COMMAND_ARRAYS
};


struct DrawCommand 
{
	DrawCommandType type;

	struct DrawParams
	{
		struct MultiDrawIndexed
		{
			int numDraws;
			uint32_t offset;
		} indexedIndirect;

		struct DrawIndexed
		{	
			// no world vbo
			uint32_t			num_indexes;
			uint32_t			index_offset;

			// world vbo
			struct WorldVBO {
				uint32_t	soft_buffer_indexes;
				uint32_t	soft_buffer_offset;
		
				int			ibo_offset;
				int			ibo_items_count;	
				VkMultiDrawIndexedInfoEXT	*ibo_items;	
			} world;
		} indexed;

		struct DrawArrays
		{
			uint32_t			num_vertexes;
		} arrays;
	} params;
};

struct DrawItem 
{
	float				mvp[16];

	int					vbo_world_index;	// world vbo/ibo
	IBO_t				*ibo;				// model vbo/ibo

	uint32_t			pipeline;
	VkPipelineLayout	pipeline_layout;
	Vk_Depth_Range		depthRange;
	qboolean			polygonOffset;
	qboolean			reset_uniform;

	qboolean			indexed;			// draw type
	qboolean			indexedIndirect;	// draw type


	struct {
		uint32_t		start, end;
		VkDescriptorSet	current[VK_DESC_COUNT];			// 0:uniform, 1:color0, 2:color1, 3:color2, 4:fog, 5:brdf lut, 6:normal, 7:physical, 8:prefilterd envmap, !9:irradiance envmap
		uint32_t		offset[VK_DESC_UNIFORM_COUNT + 1];	// 0:uniform, 1: camera, 2: light, 3:ghoul2, 4: global, ( +1 surface_sprites ssbo :( )
	} descriptor_set;

#ifdef USE_VK_PBR
	// The physically-based set, carried per item rather than per command
	// buffer, because a DrawItem is recorded now and executed later and the
	// material that was current when it was recorded is not the one that is
	// current when it runs.
	//
	// It is not in descriptor_set above because it is not bound, it is pushed,
	// and that is exactly how it came to be missing: the item path copied the
	// bound sets and a pushed set is not among them. Every Ghoul2 mesh with a
	// normal map ran a pipeline that reads set five with nothing in set five.
	const struct image_s	*pbr_source[VK_DESC_PBR_BINDING_COUNT];
	VkDescriptorImageInfo	pbr_raw[VK_DESC_PBR_BINDING_COUNT];
	qboolean				pbr_raw_set[VK_DESC_PBR_BINDING_COUNT];

	// Whether this item has a material at all. Two-dimensional draws and the
	// menu do not, and pushing five fallback images for them is not free of
	// consequence: the fallbacks are whatever tr.whiteImage and tr.emptyCubemap
	// are at that moment, and early in a run that is an image whose sampler the
	// validation layer refuses - VUID-VkWriteDescriptorSet-descriptorType-02996.
	// So the push follows the material, exactly as the immediate path's
	// pbr_dirty does.
	qboolean				pbr_used;
#endif

	VkBuffer			shade_buffers[12];
	VkDeviceSize		shade_offset[12];
	int					bind_base;
	int					bind_count;

	int					identifier;

	DrawCommand draw;
};

struct Pass
{
	int maxDrawItems;
	int numDrawItems;
	DrawItem *drawItems;
};

// all of the information needed by the back end must be
// contained in a backEndData_t.
#define MAX_FRAMES (2)
#define PER_FRAME_MEMORY_BYTES (32 * 1024 * 1024)
typedef struct backEndData_s {
	drawSurf_t			drawSurfs[MAX_DRAWSURFS];

	Allocator			*perFrameMemory;
	Pass				*currentPass;

#ifdef USE_PMLIGHT
	litSurf_t			litSurfs[MAX_LITSURFS];
	dlight_t			dlights[MAX_REAL_DLIGHTS];
#else
	dlight_t			dlights[MAX_DLIGHTS];
#endif
	trRefEntity_t		entities[MAX_REFENTITIES];
	srfPoly_t			*polys;//[MAX_POLYS];
	polyVert_t			*polyVerts;//[MAX_POLYVERTS];
	renderCommandList_t	commands;
} backEndData_t;

extern int max_polys;
extern int max_polyverts;

extern backEndData_t *backEndData;

void *R_GetCommandBuffer( int bytes );

void R_AddDrawSurfCmd( drawSurf_t *drawSurfs, int numDrawSurfs );

void RE_SetColor( const float *rgba );
void RE_StretchPic( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2, qhandle_t hShader );
void RE_Scissor( float x, float y, float w, float h );
void RE_Set2DSpace( int space, float offsetX );
void RE_Get2DSpace( float *width, float *height );
void RE_LAGoggles( void );

// The single-player screen wipe, in tr_dissolve.cpp.
qboolean RE_InitDissolve( qboolean bForceCircularExtroWipe );
qboolean RE_ProcessDissolve( void );
void R_DissolveShutdown( void );
const void *RB_Dissolve( const void *data );
void RE_RotatePic( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2,float a, qhandle_t hShader );
void RE_RotatePic2( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2,float a, qhandle_t hShader );
void RE_BeginFrame( stereoFrame_t stereoFrame );
void RE_EndFrame( int *frontEndMsec, int *backEndMsec );
void RE_TakeVideoFrame( int width, int height, byte *captureBuffer, byte *encodeBuffer, qboolean motionJpeg );

/*
Ghoul2 Insert Start
*/
// tr_ghoul2.cpp
void			Multiply_3x4Matrix( mdxaBone_t *out, mdxaBone_t *in2, mdxaBone_t *in );
extern qboolean R_LoadMDXM ( model_t *mod, void *buffer, const char *name, qboolean &bAlreadyCached );
extern qboolean R_LoadMDXA ( model_t *mod, void *buffer, const char *name, qboolean &bAlreadyCached );
void			ResetGhoul2RenderableSurfaceHeap( void );
/*
Ghoul2 Insert End
*/

void R_InitDecals( void );
void RE_ClearDecals( void );
void RE_AddDecalToScene( qhandle_t shader, const vec3_t origin, const vec3_t dir, float orientation, 
	float r, float g, float b, float a, qboolean alphaFade, float radius, qboolean temporary );
void R_AddDecals( void );

void R_BindAnimatedImage(const textureBundle_t *bundle);

qboolean ShaderHashTableExists(void);

// Vulkan
void		RB_AddDrawItem( Pass *pass, const DrawItem& drawItem );
void		RB_AddDrawItemUniformBinding( DrawItem &item, const trRefEntity_t *refEntity );
void		RB_AddDrawItemVertexBinding( DrawItem &item );
void		RB_AddDrawItemIndexBinding( DrawItem &item );

// extra vbo
void		VBO_GetDeviceBuffer( DrawItem& drawItem );
void		VBO_GetSoftbuffer( DrawItem& drawItem );

#ifdef USE_VK_PBR
// pbr
void		R_AddConvolveCubemapCmd( cubemap_t *cubemap , int cubemapId );
#endif

// shader
shader_t	*R_CreateShaderFromTextureBundle( const char *name, const textureBundle_t *bundle, uint32_t stateBits );

// debug
void		DrawTris( const shaderCommands_t *pInput );
void		R_TrisCountEndFrame( void );
void		R_TrisCount_f( void );
void		DrawNormals( const shaderCommands_t *pInput );
void		RB_ShowImages( image_t** const pImg, uint32_t numImages );

// ...
void		R_IssueRenderCommands( qboolean runPerformanceCounters );
void		WIN_Shutdown( void );

// screenshot
void		R_TakeScreenshot( int x, int y, int width, int height, char *fileName );
void		R_TakeScreenshotJPEG( int x, int y, int width, int height, char *fileName );
void		R_TakeScreenshotPNG( int x, int y, int width, int height, char *fileName );

// lights
#ifdef USE_PMLIGHT
void		vk_lighting_pass( void );
qboolean	R_LightCullBounds( const dlight_t *dl, const vec3_t mins, const vec3_t maxs );
#endif

// image
void		R_InitImagesPool();
void		R_InitImageScratch( void );
void		R_DestroyImageScratch(void);

char		*GenerateImageMappingName( const char *name );

void		vk_bind( image_t *image );
void		vk_flush_staging_buffer( qboolean final );
void		vk_alloc_staging_buffer( VkDeviceSize size );
void		vk_upload_image( image_t *image, byte *pic );
// The same upload into an image the caller has already created - LOAD-01.
// Rebuilds it only if the pixels turn out not to fit what was planned.
void		vk_upload_image_prepared( image_t *image, byte *pic );
void		R_ImageFillReport( int *prepared, int *rebuilt );

// The deferred pixel pipeline - LOAD-01. See tr_image_pipe.cpp.
image_t		*R_ImagePipeLoad( const char *name, imgFlags_t flags, uint32_t type );
void		R_ImagePipeDrain( void );
void		R_ImagePipeCancel( void );
int			R_ImagePipePending( void );
void		R_ImagePipeInit( void );
void		R_ImagePipeReport( void );
// layer is the array slice, which for anything but a cubemap is the only one
// there is. Defaulted so the eight callers that upload a plain image do not
// have to say so.
void		vk_upload_image_data( image_t *image, int x, int y, int width, int height, int mipmaps, byte *pixels, int size, qboolean update, int layer = 0 ) ;
void		vk_generate_image_upload_data( image_t *image, byte *data, Image_Upload_Data *upload_data );
// qfalse when the answer needs the pixels and pixelsDeferred said there are
// none yet. See the note above the definition.
qboolean	R_ImagePlanUpload( const image_t *image, const byte *pic, qboolean pixelsDeferred, imagePlan_t *plan );
void		vk_create_image( image_t *image, int width, int height, int mip_levels );
void		vk_clean_staging_buffer( void );

// ghoul2
void		RB_TransformBones( const trRefEntity_t *ent, const trRefdef_t *refdef );
uint32_t	RB_GetBoneUboOffset( CRenderableSurface *surf );

#ifdef VK_CUBEMAP
void		vk_generate_cubemaps( cubemap_t *cube );
#endif

// surface sprites
#ifdef USE_VBO_SS
	void	vk_clean_surface_sprites( void );
	void	vk_push_surface_sprites_cmd( const vk_ss_group_def_t *def, int firstInstance, int instanceCount );
	void	RB_SurfaceSpritesVBO( srfSprites_t *surf );
#endif

static QINLINE unsigned int log2pad(unsigned int v, int roundup)
{
	unsigned int x = 1;

	while (x < v) x <<= 1;

	if (roundup == 0) {
		if (x > v) {
			x >>= 1;
		}
	}

	return x;
}

void		ComputeColors( const int b, color4ub_t *dest, const shaderStage_t *pStage, int forceRGBGen );
void		ComputeTexCoords( const int b, const textureBundle_t *bundle );

// mikktspace
void		vk_mikkt_bsp_tri_generate( srfTriangles_t *tri );
void		vk_mikkt_bsp_face_generate( srfSurfaceFace_t *face );
// A copy of the R_FindShader counters, so a caller can keep the difference
// across its own calls without a second set that could drift from the first.
typedef struct {
	int		calls;
	int		cacheHits;
	int		fromText;
	int		fromImage;
	int64_t	lookupNs;
	int64_t	parseNs;
	int64_t	finishNs;
	int64_t	picturesNs;
} df3ShaderCost_t;

void		R_ShaderCostSnapshot( df3ShaderCost_t *out );

void		vk_mikkt_mdxm_generate( int numSurfaces, mdxmVertex_t *vertices, mdxmVertexTexCoord_t *st, vec4_t *tangents, glIndex_t *indices );
void		vk_mikkt_mdv_generate( int numSurfaces, mdvVertex_t *verts, vec4_t *tangents, mdvSt_t *st, glIndex_t *indices );

#ifdef USE_VBO
// VBO functions
extern void R_BuildWorldVBO( msurface_t *surf, int surfCount );

// Every curved surface built again at whatever r_subdivisions says now, without
// loading the map. See the block in tr_bsp.cpp.
void		R_ReTessellateWorld( void );
extern void R_BuildSurfaceSpritesVBO( const world_t &worldData, int index ) ;
extern void R_BuildMDXM( model_t *mod, mdxmHeader_t *mdxm );
extern void R_BuildMD3( model_t *mod, mdvModel_t *mdvModel );
#ifdef _G2_GORE
extern void R_CreateGoreVBO( void );
extern void R_UpdateGoreVBO( srfG2GoreSurface_t *goreSurface );
#endif

extern void VBO_PushData( int itemIndex, shaderCommands_t *input );
extern void VBO_UnBind( void );

extern void VBO_Cleanup( void );
extern void VBO_QueueItem( int itemIndex );
extern void VBO_ClearQueue( void );
extern void VBO_Flush( void );

IBO_t *R_CreateIBO( const char *name, const byte *vbo_data, int vbo_size );
VBO_t *R_CreateVBO( const char *name, const byte *vbo_data, int vbo_size );
#endif

// Dev hot reload contours (ENG-14)
void     R_UpdateImage3DInPlace( image_t *image, byte *pic, int width, int height, int depth );
qboolean RE_ReloadImageByPath( const char *vfsPath );
qboolean RE_ReloadMaterialByPath( const char *vfsPath );
int      RE_ReloadDflLighting( const char *vfsPath );
qboolean RE_ReloadShaderPak( void );
#endif