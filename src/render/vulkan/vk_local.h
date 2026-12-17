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

// WHAT USED TO BE HERE WAS SOMEBODY ELSE'S TO-DO LIST - RG-18.
//
// A block headed "Sunny: known issues/notes that I havent really looked into
// yet", inherited from JKSunny along with the code: ten lines of other people's
// unexamined problems, kept as prose at the top of a header. A list nobody owns
// is not a task list, and prose in a header is where a task goes to be read
// past. Each line was checked against this tree and then put where it belongs.
//
// Already answered, and the entry had gone stale where it stood:
//
//   attachments[MAX_ATTACHMENTS_IN_POOL + 1] and the SSAA question - answered
//   below, at the macro. The unparenthesised version really did overrun, in two
//   places by different amounts, the first time bloom and dynamic glow were
//   turned on together.
//
//   glow and distortion - both are here: r_DynamicGlow has its own blur chain
//   in the attachment pool, and refraction has its own pass and shader pair
//   (SCENE_PASS_REFRACTION, vk.shaders.refraction_vs/fs).
//
//   USE_REVERSED_DEPTH losing decals - RG-15, with the decals named as the
//   blocker rather than as a note.
//
// Live, and now rows rather than lines:
//
//   RG-22  the capture buffer on stopvideo during avi recording
//   RG-23  every surface-sprite group copies the whole of tess and says so
//   RG-24  empty descriptor-set bindings / descriptorBindingPartiallyBound
//   RG-25  tr.projectionShadowShader->sort forced to SS_BANNER because the
//          default fights the saber sort, with no explanation of why
//
// Dropped, because they were never tasks: "optimizations for worldeffects" and
// "optimizations for surfacesprites" name a file, not a defect and not a
// measurement. If either is worth doing there will be a number first.
//
// The console-font-scaling line under SSAA is inside RG-24's neighbourhood but
// is really a client-side question; it is written into RG-24's note rather than
// given a row of its own, so that it is not lost and not double-counted.
//
// The sources this renderer was assembled from, which is the one part of the
// block worth keeping where it is:
//
//   https://github.com/eternalcodes/EternalJK
//   https://github.com/ec-/Quake3e
//   https://github.com/kennyalive/Quake-III-Arena-Kenny-Edition
//   https://github.com/suijingfeng/vkQuake3

#pragma once

//#define VK_NO_PROTOTYPES
// volk owns the Vulkan prototypes: it defines VK_NO_PROTOTYPES and provides
// every entry point as a loaded pointer, which is why the 111 hand-written
// PFN_vk* declarations that used to live below are gone. Headers come from the
// system Vulkan SDK rather than a vendored copy.
#include "volk.h"

// THE TWO VERSIONS HAVE TO AGREE, AND WHICH WAY THEY DISAGREE MATTERS.
//
// volk is a table of entry points generated from a particular vk.xml; the
// headers are that same registry as declarations. When volk is the NEWER of the
// two it knows about entry points our headers do not declare, and it guards
// every one of them with a version macro - so the excess costs nothing and the
// build is correct. Reverse the order and it is not: headers that declare an
// entry point volk was not generated for leave the loader with no pointer for
// it, and the symbol resolves to whatever the linker finds, which on a
// VK_NO_PROTOTYPES build is nothing at all.
//
// So the invariant is one-sided by design, and it is written down here rather
// than remembered. As of this line the two are 309 and 359 - fifty apart, in the
// safe direction, and that gap is why it is worth asserting instead of assuming.
//
// The same form as PX_RANGE in tools/iconsgen/icons.py and MSDF_PIXEL_RANGE in
// tr_font_sdf.cpp: a number that two files must share, checked where they meet.
static_assert( VK_HEADER_VERSION <= VOLK_HEADER_VERSION,
	"Vulkan-Headers is newer than volk: volk has no entry points for what the "
	"headers now declare. Raise VOLK_HEADER_VERSION, not this line." );

// Forward-declared so the 20k line VMA header is included by exactly one
// translation unit (vk_allocator.cpp) rather than by everything.
VK_DEFINE_HANDLE(VmaAllocator)
VK_DEFINE_HANDLE(VmaAllocation)
#include "vk_retire_queue.h"
#include "vk_desc_pool_chain.h"

typedef enum {
	VK_BUFFER_MEMORY_DEVICE,      // GPU only
	VK_BUFFER_MEMORY_HOST_WRITE,  // CPU writes, GPU reads; persistently mapped
	VK_BUFFER_MEMORY_HOST_READ    // GPU writes, CPU reads; persistently mapped
} vk_buffer_memory_t;

#ifndef VK_CREATE_BUFFER
	#define VK_CREATE_BUFFER(device, info, outBuffer, name)				VK_CHECK( vkCreateBuffer( device, info, NULL, outBuffer ) )
	#define VK_DESTROY_BUFFER(device, buffer)							vkDestroyBuffer( device, buffer, NULL )
	#define VK_ALLOCATE_MEMORY(device, info, outMemory, name)			vkAllocateMemory( device, info, NULL, outMemory )
	#define VK_ALLOCATE_MEMORY_CHECK(device, info, outMemory, name)		VK_CHECK( vkAllocateMemory( device, info, NULL, outMemory ) )
	#define VK_FREE_MEMORY(device, memory)								vkFreeMemory( device, memory, NULL )
#endif


// DF3_VK_TRACE turns the renderer's own diagnostics on in a release build: the
// vk_log.log operation trace and, where the layers are installed, validation
// reporting. A debug build gives the same thing plus a debug CRT and different
// struct layouts, which on this codebase means the engine and the gamecode
// disagree about their interface and the process dies before it can log
// anything at all - a diagnostic build that cannot be diagnosed. This one is a
// release build in every other respect.
#if defined (_DEBUG) || defined (DF3_VK_TRACE)
#define USE_VK_VALIDATION
//#define USE_VK_OBJECT_TRACKER
#define USE_DEBUG_REPORT
//#define USE_DEBUG_UTILS
#endif

// The object census - see vk_census.cpp. IN EVERY BUILD, and it was not.
//
// It used to sit inside the block above, which put it in the trace build and
// the debug build and nowhere else - and the sentence justifying that said the
// opposite of what the code did: the machine that can reproduce the shutdown
// crash is the one running a PLAIN RELEASE BUILD, so a diagnostic that only
// exists in the trace build is a diagnostic that is never there when the fault
// is. Measured: a crash report and a console log from the hardware, dying
// inside vkDestroyDevice, with the line before it saying "destroying the
// device" and no census line at all - the one question the report was written
// to answer, unanswered, because the build had no census in it.
//
// It costs a pointer swap per entry point once at start-up and a row per live
// object, and prints one line at shutdown. That is not a price worth a second
// build.
#define USE_VK_CENSUS

typedef float mat4_t[16];
typedef float mat3x4_t[12];
typedef unsigned int uvec4_t[4];

#define BUFFER_OFFSET(i) ((char *)NULL + (i))

#ifndef MAX
#define MAX(x,y) ((x)>(y)?(x):(y))
#endif

#ifndef MIN
#define MIN(x,y) ((x)<(y)?(x):(y))
#endif

// DEPTH RUNS BACKWARDS IN THIS RENDERER: one at the near plane, nought at the far
// one, compared GREATER_OR_EQUAL, cleared to nought (RG-15). A float depth buffer
// keeps most of its precision near nought, the perspective divide spends most of
// the range near the eye, and running one against the other is what spreads
// precision evenly enough that a coastline a few kilometres out stops z-fighting.
//
// It used to be a define, USE_REVERSED_DEPTH, commented out because decals
// disappeared with it on. They disappeared because depth bias is DYNAMIC state
// here, so the sign flipped in the pipeline never reached the GPU, and the two
// vkCmdSetDepthBias calls pushed every decal behind its wall. A second branch
// nobody builds is how that goes unseen, so there is one path now.
//
// For the same near and far planes the two conventions are exactly
// d_reversed = 1 - d_forward, which is the whole of what a reader needs.
// Depth read back through the projection (c / ( d + b ), b and c taken from
// projectionMatrix) turns itself round and needs nothing; a shader that tests
// the depth against a constant - "1.0 is the sky" - does not, and each of those
// says so where it stands.

// Texture and geometry uploads go through a second command buffer and a pair of
// semaphores rather than blocking the frame. Quake3e turned this off by default
// in 512a2f4c, with the message "causes VK_UNKNOWN_ERROR when dealing with
// stage buffer on some systems", and their non-queue path had rotted to the
// point of not compiling while it was unreachable - which is what happens to a
// branch nobody builds.
//
// Ours is on, and there is an open fault that reproduces only on one machine:
// a crash inside vkDestroyDevice, in NVIDIA's presentation code, with our own
// object census reporting nothing left alive and the validation layer silent.
// Whether the upload queue is part of that is not known.
//
// It used to be a build option, DF3_NO_UPLOAD_QUEUE, and that was the wrong
// shape for the one question it exists to answer. The person who can reproduce
// the fault does not build this project - he installs an artifact - so a switch
// that costs a build is a switch he cannot reach, which makes it not a switch.
// The same reasoning is already written down beside DF3_VK_TRACE and it applied
// here too and was missed.
//
// So it is r_uploadQueue: archived, latched, read once into vk.useUploadQueue
// when the device is made. Latched because the staging command buffer and both
// semaphores are created with the device, and a queue that can be switched off
// halfway through a frame is a fourth path nobody asked for.
//
//     r_uploadQueue 0, then restart the game
//
// The fields below exist in both cases. They are four handles and an offset,
// and the alternative is a structure whose SHAPE depends on a switch - which is
// exactly the class of difference that cost this project a fortnight elsewhere.

//#define USE_VANILLA_SHADOWFINISH
#define USE_VK_STATS

#define	REFRACTION_EXTRACT_SCALE		1

// How far a refracting surface bends what is behind it, before r_refractionScale
// and the client's own multiplier, in the units the surface is modelled in.
// This is the figure the old shader arrived at internally; keeping it means a
// scale of one draws the effect the renderer was already aiming for.
#define	REFRACTION_BASE_THICKNESS		10.0f

// How many levels the extract's mip chain gets. Five halvings from a half-size
// screen is blurred enough for any roughness; the levels past that average
// whole regions of the screen into one colour.
#define	REFRACTION_EXTRACT_MIPS			5

// The side of the square the scene is shrunk into to find out how bright it is,
// and how many halvings that takes to reach one pixel. 256 rather than the
// window's own size because the first blit is a filtered downscale either way,
// and nine levels of chain cost less than eleven for an answer that is one
// number.
#define	TONEMAP_LUM_SIZE				256
#define	TONEMAP_LUM_MIPS				9

// PBR-32: read back the 64x64 mip (level 2: 256 -> 128 -> 64) so the CPU can
// build a trimmed log2-luminance histogram (4096 pixels, 32 KiB per slot at
// 8 B/px RGBA16F) instead of collapsing the frame to a single linear mean.
#define	TONEMAP_HIST_MIP				2
#define	TONEMAP_HIST_SIZE				64
#define	TONEMAP_HIST_PIXELS				( TONEMAP_HIST_SIZE * TONEMAP_HIST_SIZE )
#define	TONEMAP_READBACK_SLOT			( TONEMAP_HIST_PIXELS * 8 )
#define NUM_COMMAND_BUFFERS				2
#define VK_NUM_BLUR_PASSES				4
#define VK_NUM_BLOOM_MIPS				5

#define MAX_SWAPCHAIN_IMAGES			8
#define MIN_SWAPCHAIN_IMAGES_IMM		3
#define MIN_SWAPCHAIN_IMAGES_FIFO		3
#define MIN_SWAPCHAIN_IMAGES_FIFO_0		4
#define MIN_SWAPCHAIN_IMAGES_MAILBOX	3

#define MAX_VK_SAMPLERS					32

// Memory-aliasing handoff for RG-04 islands (bloom, dglow, tonemap, scene
// copy, refraction): the shared VkDeviceMemory was last touched by another
// island's fragment reads, colour-attachment writes, or transfer writes.
// Availability of those writes (plus execution ordering after reads) must
// happen before a new island acquires the memory from UNDEFINED.
constexpr VkPipelineStageFlags2 VK_ISLAND_SRC_STAGES =
	VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
	| VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
	| VK_PIPELINE_STAGE_2_TRANSFER_BIT;
constexpr VkAccessFlags2 VK_ISLAND_SRC_ACCESS =
	VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT
	| VK_ACCESS_2_TRANSFER_WRITE_BIT;

// How many replaced images one command buffer can be holding on to. See the
// retired_image note in vk_tess_s.
//
// Sixty-four is not a guess about a maximum: it is a number past which parking
// them stops being cheaper than stopping. A frame that replaces more images
// than this is loading, not drawing, and vk_retire_image falls back to waiting
// for the device rather than growing - which is correct, just slow, and says so
// in the log the first time it happens.
#define VK_MAX_RETIRED_IMAGES			64
#define MAX_VK_PIPELINES				((1024 + 128)*2)
#ifndef _DEBUG
#define USE_DEDICATED_ALLOCATION
#endif
// Every attachment this renderer can ask for in one configuration, counted by
// name rather than guessed at.
//
// What was here was ( 9 + ( ( 1 + VK_NUM_BLUR_PASSES * 2 ) * 2 ) + 1 ) + 1 with
// the last term OUTSIDE the parentheses, so the macro did not even mean the
// same number in the two places it is used: vk.image_memory got 29 entries and
// the descriptor array, written as MAX_ATTACHMENTS_IN_POOL + 1, got 30. Turning
// bloom and dynamic glow on together overran both, in that order, before the
// first frame - a combination nobody had ever selected, so nobody had ever seen
// it. An unparenthesised macro is not a constant, it is a fragment of text.
//
// The count below is a sum of named terms so that adding an attachment means
// adding a line here, next to the thing it is for.
#define MAX_ATTACHMENTS_IN_POOL			( \
	VK_NUM_BLOOM_MIPS +				/* bloom: 5-mip CoD:AW downsample/upsample pyramid (FX-08) */ \
	2 +									/* dof: half-res CoC and disc bokeh buffers (FX-03) */ \
	2 +									/* smaa: edges and blend weights buffers (FX-06) */ \
	2 +									/* godrays: half-res raymarch and bilateral blur (VOL-27) */ \
	2 +									/* cubemap colour and depth */ \
	1 +									/* brdf lookup table */ \
	2 +									/* tone map target and its luminance chain */ \
	3 +									/* screen map: colour, its multisampled copy, depth */ \
	1 +									/* shadow map atlas */ \
	1 +									/* refraction extract */ \
	1 +									/* the scene, resolved */ \
	1 +									/* the scene, multisampled */ \
	2 +									/* the occlusion term and the blur of it */ \
	1 +									/* the supersampled capture */ \
	3 )									/* depth, plus the scene depth and colour copies */

#define GLOBAL_SHADER_C
#include "../../../assets/shaders/glsl/global.h"

// The query-pool layout and the zone state machine, kept where a test can reach
// them without a device: tests/gpu_zones_test.cpp.
#include "../../core/profile.h"
#include "vk_gpu_zones.h"

// THE CEILING ON A UNIFORM BLOCK, and the reason the cluster grid is the size
// it is.
//
// maxUniformBufferRange is a device limit, and the Vulkan specification
// guarantees only 16384 bytes of it. vk_write_uniform_descriptor hands
// sizeof(vkUniformLight_t) to VkDescriptorBufferInfo::range, so a block over
// the limit is not a slow path or a missing feature - it is a validation error
// at descriptor-write time and the renderer does not start. Every desktop part
// reports 65536 and it would never be seen on the bench; the machine it breaks
// is the one nobody here owns.
//
// Held as a static assert and not as a check at init, because there is nothing
// to do about it at init: the size is a compile-time property of the struct.
#define VK_UNIFORM_BLOCK_FLOOR			16384
#define VK_STORAGE_BLOCK_FLOOR			( 128u * 1024u * 1024u )

// PBR-59: vkUniformLight_t lives in a dynamic SSBO (maxStorageBufferRange floor 128 MiB),
// while the remaining dynamic bindings stay inside the 16 KiB UBO floor.
static_assert( sizeof(vkUniformLight_t) <= VK_STORAGE_BLOCK_FLOOR,
	"vkUniformLight_t exceeds Vulkan's guaranteed maxStorageBufferRange" );
static_assert( sizeof(vkUniformGlobal_t) <= VK_UNIFORM_BLOCK_FLOOR,
	"vkUniformGlobal_t exceeds Vulkan's guaranteed maxUniformBufferRange" );
static_assert( sizeof(vkUniformBones_t) <= VK_UNIFORM_BLOCK_FLOOR,
	"vkUniformBones_t exceeds Vulkan's guaranteed maxUniformBufferRange" );

//#define MIN_IMAGE_ALIGN				( 128 * 1024 )

#define VERTEX_BUFFER_SIZE				( 4 * 1024 * 1024 )		/* by default */
#define VERTEX_BUFFER_SIZE_HI			( 8 * 1024 * 1024 )

/*
HOW MUCH TEXTURE FITS BETWEEN TWO STALLS - measured 4 September.

Two megabytes was the default and every time it filled, vk_flush_staging_buffer
submitted and BLOCKED ON A FENCE. A map moves six hundred megabytes of texture
through it:

    t1_sour   staging flushes: 152, 142 of them waited,  43 ms, 599.5 MB
    t1_rail   staging flushes: 124, 114 of them waited, 254 ms, 539.5 MB

The two numbers are the same mechanism at two different levels of GPU business.
On the first map the queue is idle and a fence wait returns almost at once; on
the second the card is drawing the map behind the loading screen and each wait
is real. 254 ms of a 393 ms loading screen, which is two thirds of it, and it
was invisible because nothing counted the flushes.

Thirty-two megabytes is not a cache and is not tuning for its own sake: it is
one flush per twenty megabytes instead of one per four, and it also stops the
buffer being reallocated in the middle of a load, because the largest single
picture with its whole mip chain now fits inside it. On a machine with sixteen
gigabytes this is two tenths of one per cent of memory, and it is the only
allocation in the renderer that stands between the CPU and the GPU on every
single texture.

The larger number is still there for devices that expose a big BAR window, where
the memory is on the card and the write goes straight across the bus.
*/
#define STAGING_BUFFER_SIZE				( 32 * 1024 * 1024 )	/* by default */
#define STAGING_BUFFER_SIZE_HI			( 64 * 1024 * 1024 )	/* enough for max.texture size upload with all mip levels at */

#define VERTEX_CHUNK_SIZE				( 768 * 1024)

#define XYZ_SIZE						( 4 * VERTEX_CHUNK_SIZE )
#define COLOR_SIZE						( 1 * VERTEX_CHUNK_SIZE )
#define ST0_SIZE						( 2 * VERTEX_CHUNK_SIZE )
#define ST1_SIZE						( 2 * VERTEX_CHUNK_SIZE )

#define XYZ_OFFSET						0
#define COLOR_OFFSET					( XYZ_OFFSET + XYZ_SIZE )
#define ST0_OFFSET						( COLOR_OFFSET + COLOR_SIZE )
#define ST1_OFFSET						( ST0_OFFSET + ST0_SIZE )

#define TESS_XYZ						( 1 )
#define TESS_RGBA0 						( 2 )
#define TESS_RGBA1 						( 4 )
#define TESS_RGBA2 						( 8 )
#define TESS_ST0   						( 16 )
#define TESS_ST1   						( 32 )
#define TESS_ST2   						( 64 )
#define TESS_NNN   						( 128 )
#define TESS_VPOS  						( 256 )	// uniform with eyePos

#ifdef USE_VK_PBR
#define TESS_TANGENT   					( 1024 )
#define TESS_LIGHTDIR   				( 2048 ) 

#define PBR_HAS_NORMALMAP				( 1 )
#define PBR_HAS_PHYSICALMAP				( 2 )
#define PBR_HAS_DELUXEMAP				( 8 )

#define PHYS_NONE						( 1 )
#define PHYS_RMO						( 2 )
#define PHYS_RMOS   					( 4 )
#define PHYS_MOXR   					( 8 )
#define PHYS_MOSR   					( 16 )
#define PHYS_ORM  						( 32 )	
#define PHYS_ORMS   					( 64 )	
#define PHYS_NORMAL   					( 128 )	
#define PHYS_NORMALHEIGHT				( 256 )	

#define LIGHTDEF_USE_LIGHTMAP			0x0001
#define LIGHTDEF_USE_LIGHT_VECTOR		0x0002
#define LIGHTDEF_USE_LIGHT_VERTEX		0x0004

// NO STATIC LIGHT, AND DYNAMIC LIGHTS ALL THE SAME.
//
// The three above say where a surface's own lighting comes from. This one says
// there is none - a "rgbGen const" wall has no lighting model at all - and that
// it still has to take dynamic lights, which is a thing the renderer could not
// say until the lights moved inside the material's own shader.
//
// Before that move a dynamic light was an extra additive pass over any surface
// with a lighting stage, whatever its rgbGen; after it, a surface is reached by
// the summed-lights code only if it compiled a per-pixel lighting variant. So
// every surface with no lighting model silently stopped being lit. See PBR-24.
#define LIGHTDEF_USE_LIGHT_DYNAMIC		0x0008
#define LIGHTDEF_LIGHTTYPE_MASK			LIGHTDEF_USE_LIGHTMAP | LIGHTDEF_USE_LIGHT_VECTOR | LIGHTDEF_USE_LIGHT_VERTEX | LIGHTDEF_USE_LIGHT_DYNAMIC

#define BUFFER_OFFSET(i)				((char *)NULL + (i))

#define ByteToFloat(a)					((float)(a) * 1.0f/255.0f)
#define FloatToByte(a)					(byte)((a) * 255.0f)

#define RGBtosRGB(a)					(((a) < 0.0031308f) ? (12.92f * (a)) : (1.055f * pow((a), 0.41666f) - 0.055f))
#define sRGBtoRGB(a)					(((a) <= 0.04045f)  ? ((a) / 12.92f) : (pow((((a) + 0.055f) / 1.055f), 2.4)) )
#endif

typedef struct textureMapType_s {
	uint32_t			type;
	const char			*suffix;
	VkComponentMapping	swizzle;
} textureMapType_t;

const textureMapType_t textureMapTypes[] = {
	{ 0,					"",			{ VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, } },
#ifdef USE_VK_PBR
	{ PHYS_RMO,				"_rmo",		{ VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_ONE,	} },
	{ PHYS_RMOS,			"_rmos",	{ VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_A, } },
	{ PHYS_MOXR,			"_moxr",	{ VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ONE } },
	{ PHYS_MOSR,			"_mosr",	{ VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_B } },
	{ PHYS_ORM,				"_orm",		{ VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY } },
	{ PHYS_ORMS,			"_orms",	{ VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY } },
	{ PHYS_NORMAL,			"_n",		{ VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_R } },
	{ PHYS_NORMALHEIGHT,	"_nh",		{ VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_R } },
#endif
};

// extra math
#define DotProduct4( a , b )			((a)[0]*(b)[0] + (a)[1]*(b)[1] + (a)[2]*(b)[2] + (a)[3]*(b)[3])
#define VectorScale4( a , b , c )		((c)[0]=(a)[0]*(b),(c)[1]=(a)[1]*(b),(c)[2]=(a)[2]*(b),(c)[3]=(a)[3]*(b))
#define Vector4Set( v, x, y, z, w )		((v)[0]=(x),(v)[1]=(y),(v)[2]=(z),v[3]=(w))
#define Vector4Copy( a, b )				((b)[0]=(a)[0],(b)[1]=(a)[1],(b)[2]=(a)[2],(b)[3]=(a)[3])
#define LERP( a, b, w )					((a)*(1.0f-(w))+(b)*(w))
#define LUMA( r, g, b )					(0.2126f*(r)+0.7152f*(g)+0.0722f*(b))
#define EPSILON 1e-6f
#ifndef SGN
#define SGN( x )						(((x) >= 0) ? !!(x) : -1)
#endif

// shaders
#define GLS_SRCBLEND_ZERO						0x00000001
#define GLS_SRCBLEND_ONE						0x00000002
#define GLS_SRCBLEND_DST_COLOR					0x00000003
#define GLS_SRCBLEND_ONE_MINUS_DST_COLOR		0x00000004
#define GLS_SRCBLEND_SRC_ALPHA					0x00000005
#define GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA		0x00000006
#define GLS_SRCBLEND_DST_ALPHA					0x00000007
#define GLS_SRCBLEND_ONE_MINUS_DST_ALPHA		0x00000008
#define GLS_SRCBLEND_ALPHA_SATURATE				0x00000009
#define	GLS_SRCBLEND_BITS		    			0x0000000f

#define GLS_DSTBLEND_ZERO						0x00000010
#define GLS_DSTBLEND_ONE						0x00000020
#define GLS_DSTBLEND_SRC_COLOR					0x00000030
#define GLS_DSTBLEND_ONE_MINUS_SRC_COLOR		0x00000040
#define GLS_DSTBLEND_SRC_ALPHA					0x00000050
#define GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA		0x00000060
#define GLS_DSTBLEND_DST_ALPHA					0x00000070
#define GLS_DSTBLEND_ONE_MINUS_DST_ALPHA		0x00000080
#define	GLS_DSTBLEND_BITS					    0x000000f0

#define GLS_BLEND_BITS							( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS )

#define GLS_DEPTHMASK_TRUE						0x00000100

#define GLS_POLYMODE_LINE						0x00001000

#define GLS_DEPTHTEST_DISABLE					0x00010000
#define GLS_DEPTHFUNC_EQUAL						0x00020000

#define GLS_ATEST_GT_0							0x10000000
#define GLS_ATEST_LT_80							0x20000000
#define GLS_ATEST_GE_80							0x40000000
#define GLS_ATEST_GE_C0							0x80000000
#define	GLS_ATEST_BITS					    	0xF0000000

#define GLS_DEFAULT								GLS_DEPTHMASK_TRUE

#ifndef GL_REPEAT
#define GL_REPEAT				0x2901
#endif
#ifndef GL_CLAMP
#define GL_CLAMP				0x2900
#endif

typedef enum {
	TYPE_COLOR_WHITE,
	TYPE_COLOR_GREEN,
	TYPE_COLOR_RED,
	TYPE_FOG_ONLY,
	TYPE_FLARE,
	TYPE_SABER,
	TYPE_FX_PARTICLE,
	TYPE_REFRACTION,

	// Liquid surfaces: a world brush face with a normal that is computed rather
	// than sampled - see liquid_frag.tmpl.
	//
	// One type for water, slime, swamp and lava rather than one each. What
	// differs between them is material parameters - how much light the body
	// absorbs, how long the waves are, whether it emits - and not the technique;
	// even lava, which is opaque and glowing, shares the normal, the motion and
	// the highlight. A second pipeline would buy a second set of permutations
	// and a second place for the two to drift apart.
	TYPE_LIQUID,

	TYPE_SINGLE_TEXTURE_DF,
	TYPE_SINGLE_TEXTURE_IDENTITY,

	// Text. The texture is a signed distance field rather than a picture of
	// letters, so the fragment shader recovers the outline from it instead of
	// sampling coverage - which is what lets one atlas serve every point size.
	TYPE_SINGLE_TEXTURE_MSDF,

	// The sky, sampled by direction out of one cubemap rather than by texture
	// coordinate out of six separate faces. The vertex carries the direction in
	// the normal slot; see skycube.vert (used by backdrop surfaces).
	TYPE_SKYCUBE,

	// SKY-01: full-screen single-triangle sky pass (no vertex buffers, ray
	// direction reconstructed from push-constant basis in skyfullscreen.vert).
	TYPE_SKY_FULLSCREEN,

	// SKY-10: full-screen analytic 2.5D distant horizon cylinder pass (uses
	// skyfullscreen.vert + skyhorizon.frag, alpha-blended behind world geometry).
	TYPE_SKY_HORIZON,

	TYPE_GENERIC_BEGIN,
	TYPE_SINGLE_TEXTURE = TYPE_GENERIC_BEGIN,

	TYPE_MULTI_TEXTURE_MUL2,
	TYPE_MULTI_TEXTURE_ADD2_IDENTITY,
	TYPE_MULTI_TEXTURE_ADD2,

	TYPE_BLEND2_ADD,
	TYPE_BLEND2_MUL,
	TYPE_BLEND2_ALPHA,
	TYPE_BLEND2_ONE_MINUS_ALPHA,
	TYPE_BLEND2_MIX_ALPHA,
	TYPE_BLEND2_MIX_ONE_MINUS_ALPHA,
	TYPE_BLEND2_DST_COLOR_SRC_ALPHA,

	TYPE_GENERIC_END = TYPE_BLEND2_DST_COLOR_SRC_ALPHA

} Vk_Shader_Type;

typedef enum {
	TRIANGLE_LIST = 0,
	TRIANGLE_STRIP,
	LINE_LIST,
	POINT_LIST
} Vk_Primitive_Topology;

// tr_main.cpp
void Matrix16Identity( mat4_t out );
void Matrix16Copy( const mat4_t in, mat4_t out );

// Instance

typedef union floatint_u
{
	int32_t		i;
	uint32_t	u;
	float		f;
	byte		b[4];
} floatint_t;

typedef struct vk_storage_buffer_s {
	VkBuffer			buffer;
	byte				*buffer_ptr;
	VmaAllocation		allocation;
	VkDescriptorSet		descriptor;
} vk_storage_buffer_t;

typedef enum {
	DEPTH_RANGE_NORMAL, // [0..1] (reversed: 1 near, 0 far)
	DEPTH_RANGE_ZERO,   // [1..1] (reversed near plane)
	DEPTH_RANGE_ONE,    // [0..0] (reversed far plane / sky)
	DEPTH_RANGE_WEAPON, // [0.7..1.0] (reversed first-person weapon)
	DEPTH_RANGE_COUNT
} Vk_Depth_Range;

typedef enum {
	RENDER_PASS_MAIN = 0,
	RENDER_PASS_SCREENMAP,
	RENDER_PASS_POST_BLEND,
	RENDER_PASS_CUBEMAP,
	RENDER_PASS_REFRACTION,

	// Depth from a light's point of view. The odd one out in this list: it has
	// no colour attachment at all, so a pipeline built for it must offer the
	// blend state zero attachments rather than one, and it is never
	// multisampled. Both are handled in vk_create_pipeline.
	RENDER_PASS_SHADOW,
	RENDER_PASS_COUNT
} renderPass_t;

typedef struct {
	uint32_t				state_bits; // GLS_XXX flags
	cullType_t				face_culling;// cullType_t

	qboolean				polygon_offset;
	qboolean				mirror;
	qboolean				vbo_ghoul2;
	qboolean				vbo_mdv;
	qboolean				vbo_instanced;

	// The depth pre-pass variant of this pipeline: same geometry, same vertex
	// shader, no colour. It is a field of the def rather than a flag beside it
	// because vk_find_pipeline_ext keys on a memcmp of the whole struct, so a
	// discriminator that lives outside it does not distinguish anything.
	qboolean				depth_only;

	Vk_Shader_Type			shader_type;	
	Vk_Primitive_Topology	primitives;
	uint32_t				surface_sprite_flags;

	// Which fog fragment shader a TYPE_FOG_ONLY pipeline gets: 0 linear,
	// 1 exponential, 2 exponential coloured by the light volume. Zero for every
	// other pipeline type, which is what memset leaves and what the fog-mode
	// default is, so nothing else in the table moves.
	//
	// In the def rather than read from vk.hw_fog at creation time for the same
	// reason depth_only is: vk_find_pipeline_ext keys on a memcmp of the whole
	// struct, so two pipelines that differ only in a global would collapse into
	// one - and the point of building both is to switch between them at draw.
	int fog_mode;

	int fog_stage; // off, fog-in / fog-out
	int line_width;
	int abs_light;
	int allow_discard;
	uint8_t stencil_ref; // MIG-07: 1..4 writes Force Sight stencil ID in main pass

	int						vk_light_flags;

#ifdef USE_VK_PBR
	uint32_t				vk_pbr_flags;
#endif
} Vk_Pipeline_Def;

typedef struct VK_Pipeline {
	Vk_Pipeline_Def def;
	VkPipeline		handle[RENDER_PASS_COUNT];
	// Has anything ever bound it - SHD-14. Not a debug flag: whether lazy
	// creation REMOVES the work or only MOVES it depends entirely on how many
	// of the pipelines a load builds are ever drawn with, and that number is
	// not guessable from the outside.
	qboolean		everBound;
} VK_Pipeline_t;

// this structure must be in sync with shader uniforms!
//
// renderMode is a float rather than an int because the whole block is memcpy'd
// into a push constant the vertex shader declares as floats; the shader casts it
// back. It carries r_debugView, which is not a debugging leftover - see the note
// over R_DebugView_f in tr_init.cpp for why a way to see one term of the
// lighting at a time is worth a push constant on every draw.
typedef struct {
	float	mvp[16];
	float	renderMode;
} pushConst;

typedef struct vkUniform_s {
	// light/env/material parameters:
	vec4_t eyePos;
	vec4_t lightPos;
	vec4_t lightColor; // rgb + 1/(r*r)
	vec4_t lightVector;

	// fog parameters:
	union {
		struct {
			vec4_t fogDistanceVector;
			vec4_t fogDepthVector;
			vec4_t fogEyeT;
			vec4_t fogColor;
		} fog;

		struct {
			vktcMod_t tcMod;
			vktcGen_t tcGen;
		} refraction;
	};

	// Object space to WORLD, for the current entity - only the rotation is read.
	//
	// The sampling works in world space because the atlas's six faces are
	// axis-aligned in it, and the light path works in object space because
	// R_TransformDlights already brought the light to meet the vertices. This
	// is the one matrix that joins them, and because it is a rotation the length
	// of the vector it turns is preserved, which is what lets the comparison
	// stay in world units.
	//
	// After the union and not before it, and that is the whole reason it is
	// here rather than next to lightPos where it reads better. Eight shaders
	// declare this block and only two of them know about these fields; a member
	// added in the middle moves the fog vectors for the other six, which is not
	// an error anywhere - it is fog sampled from the wrong offsets.
	float shadowRotation[16];

	// x: sample the shadow map at all. y: bias in WORLD units. z, w: the near
	// and far planes the map was rendered with, so the fragment can undo the
	// projection and compare in units a person can reason about.
	vec4_t shadowParams;

	// x: how far along the normal the lookup moves, in world units, before it
	// is projected. y: the filter radius in TEXELS, zero for a single tap.
	// z, w: one over the ATLAS width and height, so the shader can turn a tile
	// and a face coordinate into one texture coordinate and a radius in texels
	// into a step in it.
	vec4_t shadowParams2;

	// x: WHICH LIGHT'S CUBE, as a slot index. The atlas holds several now, one
	// under the other, so a face index is no longer a tile index. y: one over
	// the number of tile ROWS in the whole atlas, which is what turns a tile
	// coordinate into a texture coordinate - it is not a constant any more,
	// because the grid grows with r_shadowMapLights. z, w: spare.
	//
	// A third vector rather than a field squeezed into one of the two above,
	// and appended rather than inserted: eight shaders declare this block and
	// only two of them know these fields exist, so a member added in the middle
	// moves the fog vectors for the other six - which is not an error anywhere,
	// it is fog sampled from the wrong offsets.
	vec4_t shadowParams3;
} vkUniform_t;

typedef struct {
	VkSamplerAddressMode address_mode; // clamp/repeat texture addressing mode

	int gl_mag_filter; // GL_XXX mag filter
	int gl_min_filter; // GL_XXX min filter

	qboolean max_lod_1_0; // fixed 1.0 lod
	qboolean noAnisotropy;

	// What is outside the image, when the address mode says to ask.
	//
	// Every sampler in this renderer wanted transparent black until the shadow
	// map, which wants the opposite and for a reason: a fragment outside the
	// light's view is not in shadow, it is OUTSIDE, and the depth it compares
	// against has to read as "nothing was in the way" - which for a depth image
	// is one, not zero. Black there puts the whole world outside a spotlight
	// into darkness, which looks exactly like a working shadow.
	qboolean whiteBorder;
} Vk_Sampler_Def;

struct Image_Upload_Data  {
	byte *buffer;
	int buffer_size;
	int mip_levels;
	int base_level_width;
	int base_level_height;
};

// What an upload is going to be, worked out before it happens - LOAD-01.
// Filled by R_ImagePlanUpload; see the note above it for what is derivable
// without the pixels and what is not.
typedef struct {
	int			scaledWidth;			// after the power-of-two round and picmip
	int			scaledHeight;
	int			mipLevels;				// levels the upload will write, base included
	int			format;					// VkFormat
	qboolean	compressed;
	int			bytesPerPixel;			// what the GPU is given
	int			srcBytesPerPixel;		// what the caller's buffer holds
	int			scratchBytesPerPixel;	// the larger of the two
} imagePlan_t;

extern int vkSamples;
extern int vkMaxSamples;

extern unsigned char s_intensitytable[256];
// Is that table its own index everywhere - JOB-04. When it is, the pass that
// applies it has nothing to do, and today it always is.
extern qboolean s_intensityIdentity;

// Vk_World contains vulkan resources/state requested by the game code.
// It is reinitialized on a map change.
typedef struct {
	// memory allocations.

	// This flag is used to decide whether framebuffer's depth attachment should be cleared
	// with vmCmdClearAttachment (dirty_depth_attachment != 0), or it have just been
	// cleared by render pass instance clear op (dirty_depth_attachment == 0).
	int dirty_depth_attachment;

	// MVP
	float modelview_transform[16]  QALIGN(16);
} Vk_World;

typedef struct vk_tess_s {
	VkCommandBuffer		command_buffer;

	VkSemaphore			image_acquired;
	uint32_t			swapchain_image_index;
	qboolean			swapchain_image_acquired;
	qboolean			swapchain_image_inited_this_frame;
	// The timeline value this slot's last submission signals; vk_begin_frame
	// waits for it before the buffer is recorded again (RG-07 - this was a fence).
	uint64_t			submitted;
	qboolean			waitForFence;

	// Images that were replaced while this command buffer was being recorded,
	// waiting for it to finish before they can be destroyed.
	//
	// An image_t is a slot, not a resource: re-uploading one - a cinematic
	// frame that changed size, the dissolve screen, a texture reloaded - throws
	// the VkImage away and makes another in its place. The throwing away used
	// to be immediate, and immediate is a spec violation whenever anything
	// still in flight refers to it. From a trace on real hardware:
	//
	//   vkDestroyImage(): can't be called on VkImage 0xfeb... that is currently
	//   in use by VkImageView 0xfec... which is in use by VkCommandBuffer ...
	//
	// The driver survived that by about four hundred lines of log and then
	// faulted inside vkDestroyDevice, which is why the crash looked like a
	// shutdown defect for a week. It is not: the object was killed too early,
	// not too late.
	//
	// Replaced VkImage/VkImageView/VmaAllocation/VkDescriptorSet handles live
	// on vk.retired_images[] gated by vk.timeline (FND-70 + FIX-23), not on a
	// single command-buffer slot.

	VkBuffer			vertex_buffer;
	VmaAllocation		vertex_buffer_allocation;
	byte				*vertex_buffer_ptr; // pointer to mapped vertex buffer
	VkDeviceSize		vertex_buffer_offset; // moved to uint32_t in q3e:63d6d7402d78254bebe28035006fe600f645c8de

	VkBuffer			indirect_buffer;
	VmaAllocation		indirect_buffer_allocation;
	byte				*indirect_buffer_ptr; // pointer to mapped indirect buffer
	VkDeviceSize		indirect_buffer_offset;

	VkBuffer			instance_ssbo;
	VmaAllocation		instance_ssbo_allocation;
	byte				*instance_ssbo_ptr; // persistently mapped GpuInstanceData[] (MAP-01c)
	uint32_t			instance_ssbo_offset; // count of GpuInstanceData slots consumed this frame
	VkBuffer			fx_ssbo;
	VmaAllocation		fx_ssbo_allocation;
	byte				*fx_ssbo_ptr; // persistently mapped GpuFxInstance[] (FX-17)
	uint32_t			fx_ssbo_offset; // count of GpuFxInstance slots consumed this frame

	VkDescriptorSet		uniform_descriptor;

	VkDeviceSize		buf_offset[12];	// 10 is ok, bones & weights are ghoul2 vbo only anyway
	VkDeviceSize		vbo_offset[12];

	VkBuffer			curr_index_buffer;
	uint32_t			curr_index_offset;

	struct {
		uint32_t		start, end;
		VkDescriptorSet	current[VK_DESC_COUNT];			// 0:uniform, 1:color0, 2:color1, 3:color2, 4:fog, 5:brdf lut, 6:normal, 7:physical, 8:prefilterd envmap, !9:irradiance envmap
		uint32_t		offset[VK_DESC_UNIFORM_COUNT];	// 0:data, 1: camera, 2:light 3: entity, 4:ghoul2, 5:global
	} descriptor_set;

	// Actual GPU-bound pipeline layout and descriptor sets in this command buffer
	// (FIX-22): tracks what is really live on the command buffer across layout
	// switches and post-process/depth-resolve breaks.
	VkPipelineLayout	bound_layout;
	VkDescriptorSet		bound_descriptor_sets[VK_DESC_COUNT];
	
	uint32_t			num_indexes; // value from most recent vk_bind_index() call
	VkPipeline			last_pipeline;
	qboolean			dyn_state_valid;
	VkCullModeFlags		dyn_cull_mode;
	VkFrontFace			dyn_front_face;
	VkBool32			dyn_depth_test;
	VkBool32			dyn_depth_write;
	VkCompareOp			dyn_depth_compare;
#ifdef USE_VK_PBR
	// Where each of the five physically-based textures for the next draw comes
	// from. What is NOT here is the VkDescriptorImageInfo that gets pushed:
	// that is built from scratch on every push and lives on the stack.
	//
	// It used to be kept here, and keeping it is what crashed the bench. A
	// binding no call site set this draw kept the previous draw's image info,
	// and the test for "nothing set this one" was imageView == VK_NULL_HANDLE -
	// which a view destroyed by a vid_restart is not. So a handle to a
	// destroyed view went to the driver, and the validation layer segfaulted
	// dereferencing it, inside RB_Dissolve on the first wipe after a restart.
	// A stale handle that is null is caught; a stale handle that is not null is
	// exactly the case that cannot be told from a good one by looking at it.
	//
	// So the only state that survives a push is a pointer to the image, whose
	// view is read live, and the raw descriptor for the BRDF lookup table,
	// which is not an image_t and is made once per renderer life.
	const struct image_s	*pbr_source[VK_DESC_PBR_BINDING_COUNT];
	VkDescriptorImageInfo	pbr_raw[VK_DESC_PBR_BINDING_COUNT];
	qboolean				pbr_raw_set[VK_DESC_PBR_BINDING_COUNT];
	qboolean				pbr_dirty;
#endif

	// Set when vk_bind_pipeline was asked for a pipeline that has no handle
	// and could not bind one. The draw that follows has to be skipped too: a
	// draw with no graphics pipeline bound is undefined behaviour whatever the
	// bind did.
	qboolean			pipeline_missing;
	Vk_Depth_Range		depth_range;
	VkRect2D			scissor_rect;

	uint32_t			camera_ubo_offset;
	uint32_t			light_ubo_offset;
	uint32_t			entity_ubo_offset[REFENTITYNUM_WORLD + 1];
	uint32_t			bones_ubo_offset;
	uint32_t			fogs_ubo_offset;

	// THE CARD'S OWN CLOCK FOR THIS SUBMISSION: two timestamps, written at the
	// top and the bottom of this command buffer.
	//
	// Per command buffer and not one pair for the renderer, because there are
	// NUM_COMMAND_BUFFERS submissions in flight and the results of one can only
	// be read after ITS fence has been waited on. Shared, the frame being
	// recorded would overwrite the frame being read.
	//
	// timestampsWritten says the pair in the pool belongs to a submission that
	// really happened: the first use of each buffer has nothing to read, and
	// vkGetQueryPoolResults on an unwritten query is not a small number, it is
	// undefined.
	qboolean			timestampsWritten;

	// AND THE PER-PASS PAIRS. Which zone has one open, how many entries each
	// has completed, and how many were refused - see vk_gpu_zones.h, where the
	// rules live with the test that holds them.
	vkGpuZoneState_t	gpuZones;
} vk_tess_t;

// Vk_Instance contains engine-specific vulkan resources that persist entire renderer lifetime.
// This structure is initialized/deinitialized by vk_initialize/vk_shutdown functions correspondingly.
typedef struct {
	VkInstance			instance;
	VkPhysicalDevice	physical_device;
	VkSurfaceKHR		surface;
	VkSurfaceFormatKHR	base_format;
	VkSurfaceFormatKHR	present_format;

	// to prevent changes to rd-common, move these here
	char			renderer_string[MAX_STRING_CHARS];
	char			vendor_string[MAX_STRING_CHARS];
	char			version_string[MAX_STRING_CHARS];
	char			device_extensions_string[MAX_STRING_CHARS];
	char			instance_extensions_string[MAX_STRING_CHARS];

#ifdef USE_VK_VALIDATION
	#ifdef USE_DEBUG_REPORT
		VkDebugReportCallbackEXT debug_callback;
	#endif
	#ifdef USE_DEBUG_UTILS
		VkDebugUtilsMessengerEXT debug_utils_messenger;
	#endif
#endif

	uint32_t		queue_family_index;
	VkDevice		device;
	VkQueue			queue;

	VkPhysicalDeviceMemoryProperties devMemProperties;

	// WHAT THE MACHINE IS, as opposed to what this run has built on it. Read
	// once from the physical device and from the latched cvars the device is
	// made out of; none of it changes while the process lives.
	qboolean	shaderStorageImageMultisample;
	qboolean	samplerAnisotropy;
	qboolean	dedicatedAllocation;
	qboolean	debugMarkers;
	qboolean	wideLines;
	qboolean	blitEnabled;
	qboolean	pushDescriptorAvailable;
	float		maxAnisotropy;
	uint32_t	maxBoundDescriptorSets;

	// r_uploadQueue as it stood when the device was made.
	qboolean	useUploadQueue;

	// THE FOUR SETTINGS THE DEVICE ITSELF IS MADE OF, as they stood when it was
	// made: r_device, r_hdr, r_uploadQueue, r_presentBits.
	//
	// Everything else a vid_restart is asked for is a pipeline, an attachment,
	// an image or a material, and none of those is a reason to destroy the
	// machine they are built on. These four are, and this is how the renderer
	// knows: it compares them on the way back in and takes the device apart
	// only when one of them has moved.
	//
	// Compared on the way IN rather than on the way out, because a latched cvar
	// still reads as its old value until R_Register re-registers it, and that
	// happens after the shutdown and before vk_initialize.
	int			deviceSettings[4];

	// EVERYTHING BELOW THIS LINE IS BUILT ON THE DEVICE AND CAN BE REBUILT.
	//
	// Above it: the loader, the instance, the device, the surface and the facts
	// about the hardware they were chosen from. Those are made once by
	// vk_init_library and live as long as the process.
	//
	// Below it: every object vk_initialize creates and vk_shutdown destroys -
	// the swapchain, the attachments, the pipelines, the buffers, the samplers,
	// the shader modules. A renderer restart throws that half away and builds it
	// again on the same device.
	//
	// The split is a MARKER rather than a list because a list goes stale: a
	// field added next month lands on one side or the other by where it is
	// written, and the wipe is one memset from this offset to the end of the
	// struct. Add a fact about the machine above the line and a thing made out
	// of it below, and nothing else has to be told.
	char		restart_boundary;

	VkSwapchainKHR	swapchain;
	uint32_t		swapchain_image_count;
	//uint32_t		swapchain_image_index;
	VkImage			swapchain_images[MAX_SWAPCHAIN_IMAGES];
	qboolean		swapchain_images_inited[MAX_SWAPCHAIN_IMAGES];
	VkImageView		swapchain_image_views[MAX_SWAPCHAIN_IMAGES];
	VkSemaphore		swapchain_rendering_finished[MAX_SWAPCHAIN_IMAGES];
	qboolean		swapchain_suboptimal;

	VmaAllocation	image_memory[MAX_ATTACHMENTS_IN_POOL];
	uint32_t		image_memory_count;

	VkCommandPool	command_pool;
	VkCommandBuffer	staging_command_buffer;

	VkDescriptorSet	color_descriptor;
	VkDescriptorSet bloom_image_descriptor[VK_NUM_BLOOM_MIPS];
	
	VkImage			depth_image;
	VkImageView		depth_image_view;

	// A second view of depth_image, depth aspect only, for reading it as a
	// texture. The attachment view carries the stencil aspect too whenever the
	// format has one, and a view with two aspects cannot be a sampled image.
	VkImageView		depth_sample_view;
	VkDescriptorSet	depth_sample_descriptor;
	VkImageView		stencil_sample_view;       // MIG-07: stencil-only view of depth_image
	VkDescriptorSet	stencil_sample_descriptor; // MIG-07: sampled by forcesight post-pass

	// And the RESOLVED depth, which is a different image and a different
	// question. depth_sample_descriptor points at the depth ATTACHMENT and is
	// what the resolve pass reads; this points at what the resolve pass wrote -
	// single-sample, R32_SFLOAT, readable by a plain sampler2D - and is what
	// everything downstream of the break reads. Ambient occlusion is the first
	// such reader that is not a generated shader with the uniform set bound.
	VkDescriptorSet	scene_depth_descriptor;

	// The scene depth once it can be sampled: single-sample R32_SFLOAT, written
	// by the resolve pass between the opaque surfaces and the transparent ones.
	// One pixel across when soft particles are off - the descriptor still has to
	// point at something, and it does not have to be big.
	VkImage			scene_depth_image;
	VkImageView		scene_depth_image_view;

	// And the colour at the same moment: the frame as it stood before any
	// transparent surface was drawn, which is what a liquid surface refracts.
	// Taken at the same break, and only when something in the frame is going to
	// read it - see backEnd.needSceneColor.
	VkImage			scene_color_image;
	VkImageView		scene_color_image_view;

	VkImage			msaa_image;
	VkImageView		msaa_image_view;

	VkImage			color_image;
	VkImageView		color_image_view;
	
	VkImage			refraction_extract_image;
	VkImageView		refraction_extract_image_view;
	uint32_t		refraction_extract_mips;
	VkDescriptorSet	refraction_extract_descriptor;

	VkImage			bloom_image[VK_NUM_BLOOM_MIPS];
	VkImageView		bloom_image_view[VK_NUM_BLOOM_MIPS];

	// FX-03: half-resolution disc bokeh DoF buffers (aliased on VK_ISLAND_DOF).
	struct {
		VkImage			coc_image;
		VkImageView		coc_image_view;
		VkDescriptorSet	coc_descriptor;
		VkImage			bokeh_image;
		VkImageView		bokeh_image_view;
		VkDescriptorSet	bokeh_descriptor;
		uint32_t		width;
		uint32_t		height;
	} dof;
	qboolean		dofActive;

	// FX-06: spatial SMAA 1x full-res edges + blend weights (aliased via vk_frame_plan).
	struct {
		VkImage			edges_image;
		VkImageView		edges_image_view;
		VkDescriptorSet	edges_descriptor;
		VkImage			weights_image;
		VkImageView		weights_image_view;
		VkDescriptorSet	weights_descriptor;
	} smaa;
	qboolean		smaaActive;

	// VOL-27: half-resolution screen-space sun godrays (aliased via vk_frame_plan).
	struct {
		VkImage			raw_image;
		VkImageView		raw_image_view;
		VkDescriptorSet	raw_descriptor;
		VkImage			blur_image;
		VkImageView		blur_image_view;
		VkDescriptorSet	blur_descriptor;
		uint32_t		width;
		uint32_t		height;
	} godrays;
	qboolean		godraysActive;

#ifdef VK_PBR_BRDFLUT
	VkImage			brdflut_image;
	VkImageView		brdflut_image_view;
	VkDescriptorSet brdflut_image_descriptor;
#endif

	// The shadow map: one depth image holding a cube unwrapped into TILES,
	// rendered from a light and read as a texture.
	//
	// It was one square face until the light turned out to need to see in every
	// direction. A point light has no direction; the single face pointed at the
	// camera and everything outside its ninety degrees was reported unshadowed,
	// which on a lamp near a floor is most of the floor.
	//
	// Six faces in a three-by-two grid, and the grid is the reason this is
	// called an atlas rather than a cube: a real cube image would be six faces
	// of ONE light and nothing else, while tiles in a plain 2D image can hold
	// several lights side by side. Nothing does that yet - the map is still
	// filled and consumed inside one light's turn - but Clustered Forward+ is
	// still in the plan, and it is what removes "one light per pass", which is
	// the only reason one map was ever enough.
	struct {
		VkImage			depth_image;
		VkImageView		depth_image_view;
		VkDescriptorSet	descriptor;

		// One tile, square, side from r_shadowMapSize. Kept here rather than
		// read from the cvar at use, because the image was made at this size and
		// a cvar that changed underneath would describe an image that is not
		// there.
		uint32_t		tile;

		// How many tiles across and down, and the resulting image. cols is
		// three and rows is two per light.
		uint32_t		cols;
		uint32_t		rows;
		uint32_t		width;
		uint32_t		height;

		// Which tile the pass being recorded right now is drawing into.
		// get_viewport_rect reads it; there are two callers and a rule that
		// lives in one of them is a rule the other breaks.
		uint32_t		currentTile;

		// How many lights the grid was built for.
		uint32_t		lights;

		// AND HOW MANY BLOCKS OF SIX TILES THERE ARE, which stopped being the
		// same number when the sun arrived.
		//
		// rows is this times SHADOW_TILE_ROWS, and every piece of arithmetic
		// that turns a tile into a place in the image divides by THIS - the
		// fill, the debug view and the shader. It used to divide by lights,
		// which was right while the only thing in the atlas was a light.
		//
		// The sun is one more block on the end, so its cascades are tiles
		// sunSlot*6 through sunSlot*6+3 and nothing about the light blocks in
		// front of it moves. Two tiles of its block go unused: cascades are
		// four and a block is six, and a block is the unit because rows come
		// in twos.
		uint32_t		blocks;

		// Which block the sun's cascades are in, or -1 when the sun has none -
		// r_sunShadow off, or no depth format to sample.
		int				sunSlot;
	} shadowMap;

	// Where the scene is parked while it is tone mapped.
	//
	// The curve cannot be applied in place: a render pass may not read the
	// image it is writing. So the scene goes out to here with the curve on it
	// and comes back as a plain copy, which is the same two-step vk_bloom
	// already uses and the reason this needs no barriers of its own - the two
	// render passes' initial and final layouts do all of it.
	struct {
		VkImage			image;
		VkImageView		image_view;
		VkDescriptorSet	descriptor;

		// How bright the scene was, worked out by shrinking it to one pixel.
		//
		// A square with a full mip chain, because a blit halves and filters and
		// nine halvings of 256 is one pixel that is the average of all of them.
		// Square and not the shape of the window: an average has no aspect.
		VkImage			lum_image;
		VkImageView		lum_image_view;
		uint32_t		lum_mips;

		// That one pixel, on its way to the CPU. One slot per frame in flight,
		// read only after that frame's fence has been waited on - which is what
		// makes this a read of finished work rather than a race.
		VkBuffer		readback;
		VmaAllocation	readback_allocation;
		byte			*readback_ptr;

		// What the curve is multiplied by, and what it was last frame. The
		// adaptation is here rather than in a shader because the value already
		// has to come to the CPU to be read at all.
		float			exposure;
		qboolean		exposure_known;
		int				exposure_msec;

		// PBR-07: lazy pre-tonemap HDR scene readback buffer for >1.0 stats.
		VkBuffer		stats_buffer;
		VmaAllocation	stats_allocation;
		byte			*stats_ptr;
		VkDeviceSize	stats_slot_bytes;
		uint32_t		stats_width;
		uint32_t		stats_height;
		qboolean		stats_pending[NUM_COMMAND_BUFFERS];
		qboolean		stats_requested;
	} tonemap;

	// AMBIENT OCCLUSION, computed from the depth buffer between the opaque
	// surfaces and the transparent ones.
	//
	// Two channels: the visibility in the first and the view-space distance in
	// the second. The distance rides along because the blur that follows has to
	// tell one surface from another, and a second texture would mean a second
	// binding in every set and a second fetch on every tap of a 5x5 kernel.
	struct {
		VkImage			image;
		VkImageView		image_view;
		VkDescriptorSet	descriptor;
	} ao;

	// AND THE SAME AGAIN, because the blur cannot read the image it is writing.
	//
	// Twenty-five neighbours averaged in place would be twenty-five neighbours
	// some of which had already been averaged, which is a filter whose result
	// depends on the order the pixels happened to be shaded in. Two images, one
	// pass, and the second is what everything downstream reads.
	struct {
		VkImage			image;
		VkImageView		image_view;
		VkDescriptorSet	descriptor;
	} aoBlur;

	// screenmap
	struct {
		VkImage			depth_image;
		VkImageView		depth_image_view;

		VkImage			color_image_msaa;
		VkImageView		color_image_view_msaa;

		VkDescriptorSet color_descriptor;
		VkImage			color_image;
		VkImageView		color_image_view;
	} screenMap;

	// cubemap
	struct {
		VkImage			depth_image;
		VkImageView		depth_image_view;

		VkDescriptorSet color_descriptor;
		VkImage			color_image;
		VkImageView		color_image_view[7];
	} cubeMap;


	// No render passes and no framebuffers: every pass draws with dynamic
	// rendering on the render graph (RG-12) - full-screen ones on vkScreenGraph
	// and vkBlurGraph, the scene's, the screen map's, the cube faces' and the
	// shadow map's as open passes (vk_open_pass.cpp).

	struct {
		VkImage		image;
		VkImageView image_view;
	} capture;



	// ONE TIMELINE FOR THE QUEUE - RG-07, see vk_queue_submit in vk_frame.cpp.
	// Every submission signals ++timelineValue. frameValue is what the last frame
	// signalled and uploadValue what the last staging batch or one-shot did;
	// a frame waits for uploadValue on the GPU, a batch for timelineValue.
	VkSemaphore timeline;
	uint64_t timelineValue;
	uint64_t frameValue;
	uint64_t uploadValue;

	// Timeline-gated deferred destruction queue for replaced images and their
	// descriptor sets (FND-70 + FIX-23).
	vk_retired_image_t retired_images[VK_MAX_RETIRED_IMAGES * NUM_COMMAND_BUFFERS];
	uint32_t retired_image_count;

	vk_tess_t tess[NUM_COMMAND_BUFFERS], *cmd;
	int cmd_index;

	uint32_t uniform_item_size;
	uint32_t uniform_alignment;
	uint32_t storage_alignment;

	uint32_t uniform_camera_item_size;
	uint32_t uniform_global_item_size;
	uint32_t uniform_light_item_size;

	// THE GPU TIMER, and it is here because it is the only number that says
	// what the card is doing.
	//
	// The frame profile times the processor. On the bench it reports 43 ms in
	// present out of a 43.8 ms frame, and on a real machine it will report
	// something similar under vsync - and those two are indistinguishable
	// without asking the card how long IT took. One says the card is the limit;
	// the other says the card finished and the swapchain made us wait.
	//
	// A pair of timestamps per command buffer, written at the top and the
	// bottom of the submission - and, since the coarse pair answered its
	// question, VK_GPU_ZONE_SLOTS more pairs per zone per buffer beside it.
	//
	// The answer that earned the split: on the bench gpu comes back within half
	// a millisecond of present, so the card is the limit and 98% of the frame
	// is there. One number for the whole submission cannot say which pass, and
	// that is now the only question left in the frame.
	VkQueryPool			timestampPool;

	// Nanoseconds per tick, straight from the device, and how many of the
	// sixty-four bits of a timestamp actually count. The second is not
	// pedantry: 32 is a real answer on real hardware, and a 32-bit tick counter
	// wraps every few seconds. See Prof_GpuNanoseconds.
	float				timestampPeriod;
	int					timestampValidBits;
	uint32_t uniform_entity_item_size;
	uint32_t uniform_fogs_item_size;

	uint32_t ghoul2_vbo_stride;
	uint32_t mdv_vbo_stride;

#ifdef USE_VBO_SS
	vk_storage_buffer_t surface_sprites_ssbo[MAX_SUB_BSP + 1];
	uint32_t			surface_sprites_ssbo_item_size;
#endif

	// statistics
	struct {
		VkDeviceSize	vertex_buffer_max;
		uint32_t		push_size;
		uint32_t		push_size_max;
	} stats;

	// host visible memory that holds vertex, index and uniform data
	VkDeviceSize		geometry_buffer_size;
	VkDeviceSize		geometry_buffer_size_new;

	// host visible memory that holds indirect drawdata
	VkDeviceSize		indirect_buffer_size;
	VkDeviceSize		indirect_buffer_size_new;

	// per-frame instanced prop SSBO capacity in GpuInstanceData elements (MAP-01c)
	uint32_t			instance_ssbo_capacity;
	uint32_t			fx_ssbo_capacity;

	VkDescriptorPool		descriptor_pool;
	VkDescriptorPool		image_descriptor_pools[df3::kVkMaxImageDescPools];
	uint32_t				image_descriptor_pool_count;
	uint32_t				image_descriptor_pool_active;
	VkDescriptorSetLayout	set_layout_sampler;		// combined image sampler
#ifdef USE_VK_PBR
	// One set for all five physically-based textures, pushed rather than
	// allocated - see VK_DESC_PBR in shaders/glsl/global.h for why there is
	// one instead of five.
	VkDescriptorSetLayout	set_layout_pbr;
	VkDescriptorImageInfo	brdflut_descriptor_info;
#endif
	VkDescriptorSetLayout	set_layout_uniform;		// dynamic uniform buffer
	VkDescriptorSetLayout	set_layout_storage;		// feedback buffer

	// pipeline(s)
	VkPipelineLayout pipeline_layout;				// default shaders
#ifdef USE_VBO_SS
	VkPipelineLayout pipeline_layout_surface_sprite;// surface sprites
#endif
	VkPipelineLayout pipeline_layout_post_process;	// post-processing
	VkPipelineLayout pipeline_layout_blend;			// post-processing
	VkPipelineLayout pipeline_layout_godrays;		// VOL-27: set 0 uniform + set 1 blue noise + 128B push
#ifdef VK_PBR_BRDFLUT
	VkPipelineLayout pipeline_layout_brdflut;
#endif

	VkPipeline gamma_pipeline;
	VkPipeline depth_resolve_pipeline;
	VkPipeline forcesight_pipeline; // MIG-07: stencil-based Force Sight outline/aura
	VkPipeline underwater_pipeline; // MIG-01: fullscreen underwater warp + Beer-Lambert absorption
	VkPipeline motion_blur_pipeline; // FX-04: camera-only depth-reprojection motion blur
	// Two pipelines, one shader module. The first carries the curve and writes
	// the scene out to vk.tonemap.image; the second is the same module with the
	// curve switched off, copying it back into the frame.
	VkPipeline tonemap_pipeline;
	VkPipeline ao_pipeline;
	VkPipeline ao_blur_pipeline;
	VkPipeline ao_apply_pipeline;
	VkPipeline ao_debug_pipeline;
	VkPipeline tonemap_blend_pipeline;

	// The shadow map drawn into the corner of the frame. Built like the tone
	// map's second pass - the main framebuffer through the pass that loads
	// everything - because that is where a screenshot can see it.
	VkPipeline shadowmap_debug_pipeline;

	VkPipeline bloom_extract_pipeline;
	VkPipeline bloom_blur_pipeline[(VK_NUM_BLOOM_MIPS - 1) * 2]; // 4 down + 4 up (CoD:AW FX-08)
	VkPipeline bloom_blend_pipeline;
	VkPipeline dof_coc_pipeline;
	VkPipeline dof_bokeh_pipeline;
	VkPipeline dof_composite_pipeline;
	VkPipeline smaa_edge_pipeline;
	VkPipeline smaa_weights_pipeline;
	VkPipeline smaa_blend_pipeline;
	VkPipeline godrays_march_pipeline;
	VkPipeline godrays_blur_pipeline;
	VkPipeline godrays_apply_pipeline;
	VkPipeline capture_pipeline;
#ifdef VK_PBR_BRDFLUT
	VkPipeline brdflut_pipeline;
#endif

	VkPipeline refraction_capture_pipeline;

	// Standard pipeline(s)
	struct  {
		uint32_t skybox_pipeline;
		uint32_t worldeffect_pipeline[2];

		// dim 0: 0 - front side, 1 - back size
		// dim 1: 0 - normal view, 1 - mirror view

		// dim 0 is based on fogPass_t: 0 - corresponds to FP_EQUAL, 1 - corresponds to FP_LE.
		// dim 1 is directly a cullType_t enum value.
		// dim 2 is a polygon offset value (0 - off, 1 - on).
		uint32_t fog_pipelines[3][3][2][3][2];	// vbo, fog mode, fog pass, cull, offset

		// debug-visualization pipelines
		uint32_t tris_debug_pipeline;
		uint32_t tris_mirror_debug_pipeline;
		uint32_t tris_debug_green_pipeline;
		uint32_t tris_mirror_debug_green_pipeline;
		uint32_t tris_debug_red_pipeline;
		uint32_t tris_mirror_debug_red_pipeline;

		uint32_t normals_debug_pipeline;
		uint32_t surface_debug_pipeline_solid;
		uint32_t surface_debug_pipeline_outline;
		uint32_t images_debug_pipeline;
		uint32_t surface_beam_pipeline;
		uint32_t surface_axis_pipeline;
		uint32_t flare_pipeline;
		uint32_t saber_pipeline;
		uint32_t fx_particle_pipeline[4][2]; // [FxBlend][depthHack] (FX-17 / VOL-12 / VOL-07)
	} std_pipeline;

	VK_Pipeline_t	pipelines[MAX_VK_PIPELINES];
	VkPipelineCache pipelineCache;
	VmaAllocator	allocator;

	uint32_t	pipelines_count;
	uint32_t	pipelines_world_base;
	int32_t		pipeline_create_count;

	
	// shader modules.
	struct {
		// vbo 0: cpu or vbo world, 1: skinned dfo, 2: static dfo

		struct {	
			// FIVE and not four in the light dimension: none, lightmap, light
			// vector, vertex colour, and dynamic-only. See
			// LIGHTDEF_USE_LIGHT_DYNAMIC.
			VkShaderModule gen[3][5][2][2][2]; // vbo[0,1,2], light[0..4], tx[0,1], cl[0,1], fog[0,1]
			VkShaderModule gen0_ident;
			VkShaderModule fog[3][3];	// vbo[0,1,2], fog mode[linear, exp, volumetric]
			VkShaderModule inst[3][2];	// MAP-01c: instlight[none, vector, dynamic], fog[0,1]
		}	vert;

		struct {
			VkShaderModule gen0_ident;
			VkShaderModule gen0_df;
			VkShaderModule gen[5][2][2][2]; // light[0..4], tx[0,1], cl[0,1], fog[0,1]
			VkShaderModule fog[3];	// fog mode[linear, exp, volumetric]
		}	frag;

		VkShaderModule surface_sprite_fs[2];
		VkShaderModule surface_sprite_vs[2];

		VkShaderModule flare_fs;
		VkShaderModule flare_vs;
		VkShaderModule saber_fs;
		VkShaderModule saber_vs;

		VkShaderModule gamma_fs;
		VkShaderModule tonemap_fs;
		VkShaderModule ao_fs;
		VkShaderModule ao_blur_fs;
		VkShaderModule ao_apply_fs;
		VkShaderModule ao_debug_fs;
		VkShaderModule shadowmap_fs;
		VkShaderModule gamma_vs;

		VkShaderModule color_vs;
		VkShaderModule color_fs;

		VkShaderModule msdf_fs;
	VkShaderModule		skycube_vs;
	VkShaderModule		skycube_fs;
	VkShaderModule		skyfullscreen_vs;
	VkShaderModule		skyhorizon_fs;
	VkShaderModule		fx_particle_vs;
	VkShaderModule		fx_particle_fs;

		VkShaderModule bloom_fs;
		VkShaderModule bloom_down_fs;
		VkShaderModule bloom_up_fs;
		VkShaderModule bloom_blend_fs;
		VkShaderModule dof_coc_fs;
		VkShaderModule dof_bokeh_fs;
		VkShaderModule dof_composite_fs;
#ifdef VK_PBR_BRDFLUT
		VkShaderModule brdflut_fs;
#endif
		VkShaderModule filtercube_vs;
		VkShaderModule irradiancecube_fs;
		VkShaderModule prefilterenvmap_fs;
		VkShaderModule refraction_vs[3];
		VkShaderModule refraction_fs;
		VkShaderModule depth_resolve_fs[2];	// [0] single-sample, [1] multisampled
		VkShaderModule forcesight_fs[2];	// MIG-07: [0] single-sample, [1] multisampled
		VkShaderModule underwater_fs;		// MIG-01: fullscreen underwater post-pass
		VkShaderModule motion_blur_fs;		// FX-04: camera-only motion blur post-pass
		VkShaderModule smaa_edge_fs;		// FX-06: SMAA 1x edge detection
		VkShaderModule smaa_weights_fs;		// FX-06: SMAA 1x blend weights
		VkShaderModule smaa_blend_fs;		// FX-06: SMAA 1x neighborhood blend
		VkShaderModule godrays_march_fs;	// VOL-27: half-res sun godrays raymarch
		VkShaderModule godrays_blur_fs;		// VOL-27: half-res depth bilateral blur
		VkShaderModule godrays_apply_fs;	// VOL-27: full-res additive composite
		VkShaderModule liquid_vs;
		VkShaderModule liquid_fs;
	} shaders;

	uint32_t frame_count;
	qboolean clearAttachment;		// requires VK_IMAGE_USAGE_TRANSFER_DST_BIT
	qboolean fboActive;
	qboolean vboWorldActive;
	qboolean vboGhoul2Active;
	qboolean vboMdvActive;
	uint32_t model_vbo_generation;

	qboolean normalMappingActive;
	qboolean specularMappingActive;

	float maxLod;

	VkFormat depth_format;

	// Depth only, no stencil, and sampled. VK_FORMAT_UNDEFINED on a device that
	// cannot sample a depth image at all, which is what switches shadow maps
	// off rather than a cvar. See get_shadow_format.
	VkFormat shadow_format;
	VkFormat color_format;
	VkFormat bloom_format;
	VkFormat capture_format;
	// Two of them, and the pair is the point - see the note in
	// vk_initTextureCompression. Colour art is sRGB-encoded and the decode
	// belongs in the texture unit whether or not the texels are in blocks;
	// linear data must not be decoded at all.
	// AST-35: Hardware block-compressed format support flags (KTX2 BC4/BC5/BC6H/BC7).
	qboolean bc4_supported;
	qboolean bc5_supported;
	qboolean bc6h_supported;
	qboolean bc7_supported;

	VkImageLayout initSwapchainLayout;

	qboolean active;
	qboolean msaaActive;
	// Whether the alpha TEST is spread over the samples of a pixel instead of
	// deciding the whole pixel. It is a multisample setting and nothing else -
	// it can do nothing with one sample per pixel - so vk_set_multisample works
	// it out beside the sample count rather than the pipeline reading the cvar
	// on its own, which is what it used to do and what made the answer
	// unaskable.
	qboolean alphaToCoverageActive;

	// How much anisotropy the SAMPLERS are built with, 1 meaning none.
	//
	// Three numbers used to be two: what the player asked for
	// (r_ext_max_anisotropy), what the device allows (vk.maxAnisotropy, a
	// capability and therefore above the restart boundary), and what the
	// sampler actually gets. This is the third, worked out once by
	// vk_set_anisotropy instead of by every call to vk_find_sampler.
	float anisotropy;
	qboolean bloomActive;
#ifdef VK_CUBEMAP
	qboolean cubemapActive;
#endif
	qboolean refractionActive;
	qboolean softParticlesActive;
	// Whether the scene's depth and colour are COPIED at the break between the
	// opaque surfaces and the transparent ones.
	//
	// Its own flag, and that separation is a bug being paid off. Everything the
	// copy is made of - the attachment that can be sampled, the two images, the
	// framebuffer, the resolve itself - was gated on soft particles alone, and a
	// liquid surface reads exactly the same copy for a different reason. So
	// r_softParticles 0 did not turn off a fade: it turned off the BODY of every
	// liquid in the game, its refraction and its shore foam, and left the wave
	// normal and an additive highlight behind. Measured on the fixture pool with
	// the cvar off - the frame with r_liquids 1 and the frame with r_liquids 0
	// came back identical, nought pixels apart.
	qboolean sceneCopyActive;

	// Whether the scene's DEPTH is resolved at that break, which is a wider
	// question than whether its colour is copied.
	//
	// It was the same flag for both, and that was right while soft particles
	// and liquids were the only things that wanted either. Ambient occlusion
	// wants the depth and not the colour - and wants it on every view, not only
	// on views that contain something transparent. So the depth half is its own
	// answer now, and it is the union: sceneCopyActive or aoActive.
	qboolean sceneDepthActive;

	// Whether a shadow map exists at all. Not a cvar: it is off when the device
	// cannot sample a depth image, which is a fact about the machine and not a
	// preference. See get_shadow_format.
	qboolean shadowMapActive;

	// Whether the tone map's target exists. Latched from r_toneMap at start-up:
	// the curve itself can be switched at any moment, but the image it needs
	// is an attachment and those are made once.
	qboolean tonemapActive;

	// Whether the occlusion target and its pass exist. r_ambientOcclusion, on
	// the TARGETS rung: what it decides is an attachment, a render pass and the
	// pipeline built against it.
	qboolean aoActive;

	// AND HOW BIG THAT TARGET IS, which is not always the size of the frame.
	//
	// Occlusion is a low-frequency quantity - it is an integral over a
	// hemisphere, and the thing it varies with is the SHAPE of the room rather
	// than the detail on its walls - so it survives being computed at half the
	// width and half the height and stretched back out. What that buys is a
	// quarter of the marching, a quarter of the twenty-five-tap blur, and a
	// pass that no longer decides how long a frame takes on a software
	// rasteriser.
	//
	// Kept here rather than divided at each use, because five places need the
	// same two numbers - the two attachments, the two framebuffers and the two
	// render passes that begin against them - and five divisions are five
	// chances to round the odd frame width differently.
	int			aoWidth;
	int			aoHeight;

	// How many of the frame's pixels one of the above covers along each axis:
	// one, or two. The shader is handed this rather than the two sizes because
	// the only thing it does with it is turn its own pixel into a depth-buffer
	// pixel and back.
	float		aoScale;

	qboolean	offscreenRender;
	qboolean	windowAdjusted;
	int			blitX0;
	int			blitY0;
	int			blitFilter;

	// Fog mode
	// 1: legacy fog
	// 2: legacy "hardware" fog + stage collapsing
	// 3: legacy fog + stage collapsing
	uint32_t	hw_fog;

	uint32_t screenMapWidth;
	uint32_t screenMapHeight;
	uint32_t screenMapSamples;

	int		ctmu;	// current texture index

	uint32_t renderWidth;
	uint32_t renderHeight;

	float	renderScaleX;
	float	renderScaleY;
	float	yscale2D;
	float	xscale2D;

	renderPass_t renderPassIndex;

	// How many sets the main pipeline layout has: the full VK_DESC_COUNT, or
	// four on a device sitting at the Vulkan minimum. Nothing may bind or update
	// a set at or above this.
	uint32_t descriptorSetCount;

	// Said once per slot per renderer, so that a draw which left one empty is
	// named rather than counted. See the fill loop in vk_bind_descriptor_sets.
	qboolean descriptorGapReported[VK_DESC_COUNT];
	
	// The staging batch submitted and not yet waited for, 0 when there is none -
	// what aux_fence and aux_fence_wait said together before RG-07.
	uint64_t stagingValue;

	struct staging_buffer_s {
		VkBuffer handle;
		VmaAllocation allocation;
		VkDeviceSize size;
		byte *ptr; // pointer to mapped staging buffer
		// Stays 0 for the whole run when the queue is off: every upload is
		// submitted where it is made, so nothing accumulates here.
		VkDeviceSize offset;
	} staging_buffer;

	struct samplers_s {
		int count;
		Vk_Sampler_Def def[MAX_VK_SAMPLERS];
		VkSampler handle[MAX_VK_SAMPLERS];
		int filter_min;
		int filter_max;

		// And what the cached samplers were built with. The cache is keyed on
		// Vk_Sampler_Def, which does not carry anisotropy - so without this a
		// change to it would hand every caller back the sampler it already had.
		float anisotropy;
	} samplers;

	struct defaults_t {
		VkDeviceSize staging_size;
		VkDeviceSize geometry_size;
	} defaults;

	char driverNote[200];

	struct {
		VkDescriptorSet *descriptor;
		uint32_t descriptor_size;
	} debug;

} Vk_Instance;

extern Vk_Instance	vk;				// shouldn't be cleared during ref re-init
extern Vk_World		vk_world;		// this data is cleared during ref re-init

// ...
qboolean	vk_surface_format_color_depth( VkFormat format, int* r, int* g, int* b );
void		vk_set_clearcolor( void );
void		vk_create_window( void );
void		vk_initialize( void );
// What a shutdown leaves behind. See vk_shutdown.
typedef enum {
	VK_SHUTDOWN_RESTART,	// the device stays; everything built on it goes
	VK_SHUTDOWN_DEVICE,		// the device goes too
	VK_SHUTDOWN_QUIT		// the process is ending; the driver is left alone
} vk_shutdown_t;

void		vk_shutdown( vk_shutdown_t how );
void		vk_destroy_device( qboolean deinit );
// Installs a process-wide fault handler that writes a symbolised stack to
// df3_crash.txt next to the executable. Cheap, always on: the cost of not
// having it is a round trip to the machine that crashed.
//
// Must be paired. The engine unloads this module on every vid_restart, and a
// handler the operating system still points at, in freed memory, turns the next
// exception of any kind into an access violation.
void		vk_staging_note( const char *what, int size );
void		vk_staging_report( void );
void		vk_install_crash_handler( void );
void		vk_remove_crash_handler( void );
void		vk_symbolise_address( uint64_t address, char *out, size_t outSize );

#ifdef USE_VK_CENSUS
void		vk_census_install( void );
void		vk_census_shutdown( void );
void		vk_census_report( void );
void		vk_census_add( const char *kind, uint64_t handle, uint64_t site );
void		vk_census_remove( const char *kind, uint64_t handle );
// For the objects VMA makes on our behalf, which the pointer hook cannot see.
// The site recorded is the caller of the wrapper the macro sits in, which is
// the line worth naming rather than the wrapper itself.
#if defined( _MSC_VER )
#define VK_CENSUS_HERE()				( (uint64_t)(uintptr_t)_ReturnAddress() )
#elif defined( __GNUC__ ) || defined( __clang__ )
#define VK_CENSUS_HERE()				( (uint64_t)(uintptr_t)__builtin_return_address( 0 ) )
#else
#define VK_CENSUS_HERE()				( (uint64_t)0 )
#endif
#define VK_CENSUS_ADD( kind, handle )		vk_census_add( kind, (uint64_t)(handle), VK_CENSUS_HERE() )
#define VK_CENSUS_REMOVE( kind, handle )	vk_census_remove( kind, (uint64_t)(handle) )
#else
#define VK_CENSUS_ADD( kind, handle )		do {} while ( 0 )
#define VK_CENSUS_REMOVE( kind, handle )	do {} while ( 0 )
#endif
void		vk_init_library( void );
void		vk_deinit_library( void );
void		get_viewport( VkViewport *viewport, Vk_Depth_Range depth_range );
void		get_viewport_rect( VkRect2D *r );
void		get_scissor_rect( VkRect2D *r );
void		myGlMultMatrix( const float *a, const float *b, float *out );
qboolean	vk_select_surface_format( VkPhysicalDevice physical_device, VkSurfaceKHR surface );
void		vk_setup_surface_formats( VkPhysicalDevice physical_device );
qboolean	R_CanMinimize( void );

// pipeline
void		vk_create_pipelines(void);
void		vk_alloc_persistent_pipelines( void );
void		vk_create_descriptor_layout( void );
void		vk_create_pipeline_layout( void );
VkPipelineLayout vk_pipeline_layout( uint32_t pipeline );
void		vk_set_render_scale( void );
void		vk_set_render_size( void );
void		vk_set_blit( void );
void		vk_set_multisample( void );
void		vk_set_scene_features( void );
void		vk_set_bloom( void );
void		vk_set_shadowmap( void );
void		vk_set_anisotropy( void );
void		vk_set_ao( void );
void		vk_ao_size( void );
qboolean	vk_ao_prepare_push( void );
void		vk_ao_record_draw( VkCommandBuffer cmd );
void		vk_ao_record_blur( VkCommandBuffer cmd );
void		vk_ao_debug( void );
void		vk_destroy_pipelines( qboolean reset );
void		vk_destroy_world_pipelines( uint32_t base );
void		vk_apply_dynamic_draw_state( const Vk_Pipeline_Def *def );
void		vk_invalidate_dynamic_draw_state( void );
void		vk_reapply_dynamic_draw_state( void );
void		vk_update_post_process_pipelines( void );

// swapchain
void		vk_restart_swapchain( const char *funcname );
void		vk_restart_presentation( const char *funcname );
void		vk_destroy_swapchain( void );
void		vk_create_swapchain( VkPhysicalDevice physical_device, VkDevice device,
	VkSurfaceKHR surface, VkSurfaceFormatKHR surface_format, VkSwapchainKHR *swapchain);

// frame
void		vk_begin_frame( void );
void		vk_end_frame( void );
void		vk_present_frame( void );
void		vk_create_sync_primitives( void );
void		vk_destroy_sync_primitives( void );
void		vk_release_geometry_buffers( void );
void		vk_release_indirect_buffers( void );
void		vk_release_instance_ssbos( void );
void		vk_release_fx_ssbos( void );
void		vk_wait_idle( void );
void		vk_flush_staging_buffer( qboolean final );
qboolean	vk_stage_buffer_copy( VkBuffer dst, const byte *data, int size );
void		vk_buffer_cost_report( void );
void		vk_staging_cost_report( void );

// IS THIS FORMAT MADE OF BLOCKS, asked in one place because it was asked in four
// and adding the second block format missed three of them.
//
// A block format is not addressable per texel: its size is not width x height x
// bytes, it cannot be resampled as pixels, and its name in a diagnostic is not
// the name of a channel layout. Every one of those is a switch somewhere, and
// every one of them listed VK_FORMAT_BC3_UNORM_BLOCK by hand.
// int rather than VkFormat: image_t::internalFormat is an int, and every caller
// has one. Widening the parameter is cheaper than a cast at four call sites,
// which is the kind of cast that later hides a real mistake.
static inline qboolean vk_format_is_block( int format )
{
	switch ( (VkFormat)format ) {
	case VK_FORMAT_BC3_UNORM_BLOCK:
	case VK_FORMAT_BC3_SRGB_BLOCK:
	case VK_FORMAT_BC4_UNORM_BLOCK:
	case VK_FORMAT_BC4_SNORM_BLOCK:
	case VK_FORMAT_BC5_UNORM_BLOCK:
	case VK_FORMAT_BC5_SNORM_BLOCK:
	case VK_FORMAT_BC6H_UFLOAT_BLOCK:
	case VK_FORMAT_BC6H_SFLOAT_BLOCK:
	case VK_FORMAT_BC7_UNORM_BLOCK:
	case VK_FORMAT_BC7_SRGB_BLOCK:
		return qtrue;
	default:
		return qfalse;
	}
}
qboolean	vk_ktx2_format_supported( uint32_t vkFormat );
void		vk_queue_wait_idle( void );
uint64_t	vk_queue_submit( VkCommandBuffer commandBuffer,
			const VkSemaphore *binaryWaits, const VkPipelineStageFlags *binaryStages, uint32_t binaryWaitCount,
			const VkSemaphore *binarySignals, uint32_t binarySignalCount,
			uint64_t timelineWait, VkPipelineStageFlags timelineStage );
qboolean	vk_timeline_wait( uint64_t value, const char *where, void ( *onFail )( void ) = nullptr );
void		vk_release_resources( void );
void		vk_release_resources_ex( qboolean keepPipelines );
void		vk_read_pixels( byte *buffer, uint32_t width, uint32_t height );

// vbo
void		vk_release_model_vbo( void );

int			get_mdv_stride( void );
int			get_mdxm_stride( void );

// shader
void		vk_create_shader_modules( void );
void		vk_destroy_shader_modules( void );

// command
VkCommandBuffer vk_begin_command_buffer( void );
void		vk_end_command_buffer( VkCommandBuffer command_buffer, const char *location );

// What the one-shot path cost since the last time it was reported. See the note
// in vk_cmd.cpp: RG-08 is a guess until these are numbers.
extern int	vk_one_shot_count;
extern int	vk_one_shot_wait_ms;
extern int	vk_one_shot_worst_ms;
extern const char *vk_one_shot_worst_where;
void		vk_create_command_pool( void );
void		vk_create_command_buffer( void );
void		vk_submit_image_barrier( VkCommandBuffer cb, const VkImageMemoryBarrier2 *barrier );
void vk_record_mip_layout_transition( VkCommandBuffer cmdBuf, VkImage image, uint32_t level,
	VkImageLayout old_layout, VkImageLayout new_layout );
void vk_record_image_layout_transition( VkCommandBuffer cmdBuf, VkImage image, 
	VkImageAspectFlags image_aspect_flags, 
	VkImageLayout old_layout, VkImageLayout new_layout, uint32_t src_stage_override, uint32_t dst_stage_override );


// memory
uint32_t	vk_find_memory_type( uint32_t memory_type_bits, VkMemoryPropertyFlags properties );
uint32_t	vk_find_memory_type_lazy( uint32_t memory_type_bits, VkMemoryPropertyFlags properties, VkMemoryPropertyFlags *outprops );

// attachment
void		vk_create_attachments( void );
void		vk_destroy_attachments( void );
void		vk_update_attachment_descriptors( void );
void		vk_update_sky_cube_descriptor( void );
void		vk_clear_color_attachments( const vec4_t color );
void		vk_clear_depthstencil_attachments( qboolean clear_stencil );

// shade geometry
void		vk_set_2d( void );
void		vk_set_2d_scissor( float x, float y, float w, float h );
void		vk_get_2d_viewport( float *x, float *y, float *w, float *h, float *virtualW );
float		vk_ui_scale( void );
void		vk_clear_2d_scissor( void );
void		vk_set_depthrange( const Vk_Depth_Range depthRange );


pushConst	*vk_get_push_constant();

void		vk_update_mvp( const float *m );

void		vk_select_texture( const int index );
uint32_t	vk_tess_index( uint32_t numIndexes, const void *src );
#ifdef USE_VBO
void		vk_draw_indexed( uint32_t indexCount, uint32_t firstIndex );
#endif
void		vk_bind_index_buffer( VkBuffer buffer, uint32_t offset, VkIndexType type = VK_INDEX_TYPE_UINT32 );
void		vk_bind_index( void );
void		vk_bind_index_ext( const int numIndexes, const uint32_t *indexes );
void		vk_bind_pipeline( uint32_t pipeline );
void		vk_draw_geometry( Vk_Depth_Range depth_range, qboolean indexed );
void		vk_bind_geometry( uint32_t flags );
void		vk_bind_geometry_buffer( void );
void		vk_reset_descriptor( int index);
void		vk_clear_descriptor_cache( void );
void		vk_update_uniform_descriptor( VkDescriptorSet descriptor, VkBuffer buffer, VkBuffer instance_buffer, VkBuffer fx_buffer );
void		vk_create_instance_ssbo( uint32_t capacity );
uint32_t	vk_upload_instances( const void *data, uint32_t count, uint32_t *outFirstInstance );
void		vk_create_fx_ssbo( uint32_t capacity );
uint32_t	vk_upload_fx_instances( const void *data, uint32_t count, uint32_t *outFirstInstance );
void		vk_create_storage_buffer( vk_storage_buffer_t *out, uint32_t size, const char *name );
void		vk_update_descriptor_offset( int index, uint32_t offset );
void		vk_init_descriptors( void );
void		vk_create_vertex_buffer( VkDeviceSize size );
void		vk_create_indirect_buffer( VkDeviceSize size );
VkBuffer	vk_get_vertex_buffer( void );
void		vk_update_descriptor( int tmu, VkDescriptorSet curDesSet );
#ifdef USE_VK_PBR
void		vk_update_pbr_descriptor( int binding, const struct image_s *image );
void		vk_update_pbr_descriptor_raw( int binding, const VkDescriptorImageInfo *info );

// Both paths to a draw need this, which is why it takes its images as
// arguments instead of reading vk.cmd. See the note above the definition.
void		vk_push_pbr_descriptor( VkPipelineLayout layout,
				const struct image_s * const *sources,
				const VkDescriptorImageInfo *raw, const qboolean *raw_set );
#endif
uint32_t	vk_find_pipeline_ext( uint32_t base, const Vk_Pipeline_Def *def, qboolean use );
VkPipeline	vk_gen_pipeline( uint32_t index );
// qfalse when a pipeline should be built on the first draw that needs it
// rather than when the material is finished - SHD-14.
qboolean	vk_pipeline_eager( void );
void		vk_pipeline_bound( uint32_t index );
// Where a frame boundary spends its wall clock - LOAD-11.
void		vk_frame_cost_report( void );
extern int64_t	vk_frameIdleNs;
extern int64_t	vk_frameStagingNs;
extern int64_t	vk_frameFenceNs;
extern int64_t	vk_frameAcquireNs;
extern int64_t	vk_frameSubmitNs;
extern int64_t	vk_framePresentNs;
extern int		vk_frameCounted;
void		vk_end_render_pass( void );

// The card's clock around one pass. Begin names a zone; end closes whatever is
// open and is called from vk_end_render_pass, so no pass has to remember which
// one it was. See vk_gpu_zones.h.
void		vk_gpu_zone_begin( int zone );
void		vk_gpu_zone_end( void );
// The passes that draw into the scene's attachments - the colour buffer, the
// depth, the multisampled colour - as open passes on the render graph, each with
// its own load and store ops (vk_begin_scene_pass, RG-12).
typedef enum {
	SCENE_PASS_MAIN,
	SCENE_PASS_REFRACTION,
	SCENE_PASS_POST_DEPTH,
	SCENE_PASS_COUNT
} vkScenePassId_t;

static inline qboolean vk_format_has_stencil( VkFormat format )
{
	return ( format == VK_FORMAT_D16_UNORM_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT
		|| format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_S8_UINT ) ? qtrue : qfalse;
}

// The scene's attachments as a pipeline names them, for everything drawn into
// them with dynamic rendering.
static inline void vk_scene_rendering_formats( VkPipelineRenderingCreateInfo *info )
{
	info->colorAttachmentCount = 1;
	info->pColorAttachmentFormats = &vk.color_format;
	info->depthAttachmentFormat = vk.depth_format;
	info->stencilAttachmentFormat = vk_format_has_stencil( vk.depth_format ) ? vk.depth_format : VK_FORMAT_UNDEFINED;
}

void		vk_begin_main_render_pass( void );
void		vk_get_pipeline_def( uint32_t pipeline, Vk_Pipeline_Def *def );
void		*vk_reserve_uniform( size_t size, uint32_t *offset );
uint32_t	vk_append_uniform( const void *uniform, size_t size, uint32_t min_offset );
void		*vk_reserve_light_ssbo( uint32_t *out_offset );
uint32_t	vk_push_uniform_bones( const float *matrices, uint32_t numBones );

// image process
void		R_SetColorMappings( void );
void		R_LightScaleTexture( byte *in, int inwidth, int inheight );
void		ResampleTexture( unsigned *in, int inwidth, int inheight, unsigned *out, int outwidth, int outheight );
byte		*R_ResampleRowScratch( size_t size );
void		R_BlendOverTexture( unsigned char *data, const uint32_t pixelCount, const uint32_t l );
void		R_MipMap( byte *out, byte *in, int width, int height );
void		R_MipMap2( unsigned* const out, unsigned* const in, int inWidth, int inHeight );

// image
void		vk_texture_mode( const char *string, const qboolean init );
void		R_LoadHDRImage( const char* filename, byte** data, int* width, int* height );

// What happens to a picture AFTER it is decoded - the second half of the load's
// nine seconds. See the note above vk_generate_image_upload_data.
void		R_ImageUploadCostReport( void );

// And where the one call to load the world map goes - LOAD-05. See the note
// above RE_LoadWorldMap_Actual.
void		R_WorldLoadReport( void );

// What looking a pipeline up costs against what creating one costs - LOAD-05.
// See the note above vk_find_pipeline_ext.
void		vk_pipeline_cost_report( void );
void		vk_destroy_samplers( void );
VkSampler	vk_find_sampler( const Vk_Sampler_Def *def );
void		vk_delete_textures( void );
#if 0
void		vk_record_buffer_memory_barrier( VkCommandBuffer cb, VkBuffer buffer,
				VkDeviceSize size, VkDeviceSize offset,
				VkPipelineStageFlags2 src_stages, VkPipelineStageFlags2 dst_stages,
				VkAccessFlags2 src_access, VkAccessFlags2 dst_access );
#endif
// post-processing
void		vk_begin_post_blend_render_pass( vkScenePassId_t pass, qboolean clearValues );

// unified post-process render graph (RG-28: DoF + bloom + HDR stats + tonemap)
void		vk_begin_shadow_render_pass( void );
qboolean	vk_run_post_process( qboolean reopenFor2D );
void		vk_shadowmap_debug( void );
uint32_t	vk_shadow_debug_side( void );
uint32_t	vk_shadow_debug_width( void );
void		vk_tonemap_exposure( void );
void		vk_hdr_stats_request_f( void );
void		vk_hdr_stats_shutdown( void );

// refraction
void		vk_refraction_extract( void );
void		vk_begin_post_refraction_extract_render_pass( void );

// soft particles & AO (unified mid-frame render graph, RG-28)
void		vk_depth_resolve_and_ao( qboolean wantAo );
void		vk_depth_resolve( void );
// After a pass that bound its own pipeline and sets: the surface drawing's
// pipeline, sets and dynamic state put back as vk.cmd records them.
void		vk_restore_state_after_post_process( void );
void		vk_begin_post_depth_extract_render_pass( void );

// cubemap
#ifdef VK_CUBEMAP
void		vk_begin_cubemap_render_pass( void );
void		vk_create_cubemap_prefilter( void );
void		vk_destroy_cubemap_prefilter( void );
#endif

#ifdef VK_PBR_BRDFLUT
void		vk_create_brfdlut( void );
#endif

// info
const char	*vk_format_string( VkFormat format );
const char	*vk_result_string( VkResult code );

// vk_allocator.cpp
void		vk_create_allocator( void );
void		vk_destroy_allocator( void );
qboolean	vk_create_image_memory( const VkImageCreateInfo *desc, VkImage *image, VmaAllocation *allocation, const char *name );
void		vk_destroy_image_memory( VkImage *image, VmaAllocation *allocation );
void		vk_release_retired_images( void );
void		vk_release_retired_images_all( void );
void		vk_stamp_retired_images( uint64_t value );
qboolean	vk_alloc_image_memory( VkImage image, qboolean transient, VmaAllocation *allocation, const char *name );
qboolean	vk_alloc_aliased_image_memory( const VkImage *images, uint32_t count, const VkMemoryRequirements *reqs, VmaAllocation *allocation, const char *name );
qboolean	vk_create_buffer_memory( const VkBufferCreateInfo *desc, vk_buffer_memory_t kind, VkBuffer *buffer,
				VmaAllocation *allocation, void **mapped, const char *name );
void		vk_destroy_buffer_memory( VkBuffer *buffer, VmaAllocation *allocation );
void		vk_free_image_memory( VmaAllocation *allocation );
void		vk_print_memory_usage( void );

// vk_pipeline_cache.cpp
void		vk_create_pipeline_cache( void );
void		vk_save_pipeline_cache( void );
void		vk_destroy_pipeline_cache( void );
void		vk_reset_pipeline_cache( void );
const char	*vk_shadertype_string( Vk_Shader_Type code );
const char	*renderer_name( const VkPhysicalDeviceProperties *props );
void		vk_get_vulkan_properties( VkPhysicalDeviceProperties *props );
void		vk_info_f( void );
void		GfxInfo_f( void );

// debug
void		vk_set_object_name( uint64_t obj, const char *objName, VkDebugReportObjectTypeEXT objType );
#define		VK_SET_OBJECT_NAME( obj, objName, objType) vk_set_object_name( (uint64_t)( obj ), ( objName ), ( objType ) );

void		vk_check_result( VkResult result, const char *call, const char *file, int line );
void		vk_alloc_image_descriptor_set( VkDescriptorSet *outSet, VkDescriptorPool *outPool );
void		vk_free_image_descriptor_set( VkDescriptorPool pool, VkDescriptorSet *set );
void		vk_reset_image_descriptor_pools( void );
void		vk_destroy_image_descriptor_pools( void );

#define VK_CHECK( function_call ) do { \
	const VkResult vk_check_res_ = ( function_call ); \
	if ( vk_check_res_ < 0 ) { \
		vk_check_result( vk_check_res_, #function_call, __FILE__, __LINE__ ); \
	} \
} while ( 0 )

void		vk_debug( const char *msg, ... );
void		R_DebugGraphics( void );

#ifdef USE_VK_VALIDATION
	void	vk_create_debug_callback( void );

#ifdef USE_DEBUG_UTILS
	void	vk_create_debug_utils( VkDebugUtilsMessengerCreateInfoEXT &desc );
#endif
#endif

#ifdef USE_VK_OBJECT_TRACKER
	void		vk_dump_tracked_objects( void );

	void		vk_create_tracked_buffer( VkDevice device, const VkBufferCreateInfo* createInfo, VkBuffer* outBuffer, const char* debugName, const char* file, int line, const char* function );
	void		vk_destroy_tracked_buffer( VkDevice device, VkBuffer buffer );

	VkResult	vk_allocate_tracked_memory( VkDevice device, const VkMemoryAllocateInfo* allocInfo, VkDeviceMemory* outMemory, const char* debugName, const char* file, int line, const char* function );
	void		vk_allocate_tracked_memory_checked( VkDevice device, const VkMemoryAllocateInfo* allocInfo, VkDeviceMemory* outMemory, const char* debugName, const char* file, int line, const char* function );
	void		vk_free_tracked_memory( VkDevice device, VkDeviceMemory memory );
	
	#define VK_CREATE_BUFFER( device, info, outBuffer, name )				vk_create_tracked_buffer( device, info, outBuffer, name, __FILE__, __LINE__, __func__ )
	#define	VK_DESTROY_BUFFER( device, buffer )								vk_destroy_tracked_buffer( device, buffer )

	#define	VK_ALLOCATE_MEMORY( device, info, outMemory, name )				vk_allocate_tracked_memory( device, info, outMemory, name, __FILE__, __LINE__, __func__ )
	#define	VK_ALLOCATE_MEMORY_CHECK( device, info, outMemory, name )		vk_allocate_tracked_memory_checked( device, info, outMemory, name, __FILE__, __LINE__, __func__ )

	#define	VK_FREE_MEMORY( device, memory )								vk_free_tracked_memory( device, memory )
#else
	#define VK_CREATE_BUFFER(device, info, outBuffer, name)				VK_CHECK( vkCreateBuffer( device, info, NULL, outBuffer ) )
	#define VK_DESTROY_BUFFER(device, buffer)							vkDestroyBuffer( device, buffer, NULL )
	#define VK_ALLOCATE_MEMORY(device, info, outMemory, name)			vkAllocateMemory( device, info, NULL, outMemory )
	#define VK_ALLOCATE_MEMORY_CHECK(device, info, outMemory, name)		VK_CHECK( vkAllocateMemory( device, info, NULL, outMemory ) )
	#define VK_FREE_MEMORY(device, memory)								vkFreeMemory( device, memory, NULL )
#endif // USE_VK_OBJECT_TRACKER