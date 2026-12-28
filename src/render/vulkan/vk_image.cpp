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
#include "vk_lut.h"
#include "vk_sampler_policy.h"
#include "tr_smaa_lut.h"
#include "tr_godrays.h"
#include "vk_vram_budget.h"
#include "asset/dfm.h"
#include <vector>

// stb_image allocates the picture it returns, and R_LoadHDRImage hands that
// straight to the caller - so it has to come from the same place as every other
// decoded picture in this renderer, or one of the two would be freed with the
// wrong function. Not the zone: see tr_image_decode.cpp for why - LOAD-01.
static void* R_LocalMalloc(size_t size)
{
	return R_ImageAllocPixels(size);
}

[[maybe_unused]] static void* R_LocalReallocSized(void* ptr, size_t old_size, size_t new_size)
{
	void* mem = R_ImageAllocPixels(new_size);
	if (mem && ptr)
	{
		memcpy(mem, ptr, old_size);
		R_ImageFreePixels(ptr);
	}
	return mem;
}
static void R_LocalFree(void* ptr)
{
	if (ptr)
		R_ImageFreePixels(ptr);
}

#define STBI_MALLOC R_LocalMalloc
#define STBI_REALLOC_SIZED R_LocalReallocSized
#define STBI_FREE R_LocalFree

#define STB_IMAGE_IMPLEMENTATION

#define STBI_TEMP_ON_STACK
#define STBI_ONLY_HDR
#include <utils/stb_image.h>

#include "asset/ktx2.h"

#define	DEFAULT_SIZE	16
#define FILE_HASH_SIZE	1024
#define	DLIGHT_SIZE		16
#define	FOG_S			256
#define	FOG_T			32

static image_t *hashTable[FILE_HASH_SIZE];

int		gl_filter_min = GL_NEAREST_MIPMAP_NEAREST;
int		gl_filter_max = GL_NEAREST;

textureMode_t modes[] = {
	{"GL_NEAREST", GL_NEAREST, GL_NEAREST},
	{"GL_LINEAR", GL_LINEAR, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_NEAREST", GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_NEAREST", GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR},
	{"GL_NEAREST_MIPMAP_LINEAR", GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST},
	{"GL_LINEAR_MIPMAP_LINEAR", GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR}
};

static uint32_t vk_find_texture_type( const uint32_t type ) {
#ifdef USE_VK_PBR	
	for ( uint32_t i = 0 ; i < ARRAY_LEN( textureMapTypes ) ; i++ ) {
		if ( textureMapTypes[i].type == type )
			return i;
	}
#endif
	return  0; // identity
}

void vk_update_descriptor_set( image_t *image, qboolean mipmap );

/*
=================
Pool and scratch
=================
*/
#define IMAGE_POOL_INITIAL_CAPACITY 1024
#define IMAGE_UPLOAD_SCRATCH_MIN    (64 * 1024 * 1024)
#define IMAGE_RESAMPLE_SCRATCH_MIN  (32 * 1024 * 1024)

typedef struct {
	byte	*buffer;
	size_t	size;
} imageScratchBuffer_t;

typedef struct imageScratch_s {
	imageScratchBuffer_t upload;
	imageScratchBuffer_t resample;
	imageScratchBuffer_t mip;
	imageScratchBuffer_t convert;
	imageScratchBuffer_t resampleRows;
} imageScratch_t;

static imageScratch_t s_imageScratch;

static byte* R_ImageScratchAlloc( imageScratchBuffer_t *scratch, size_t size )
{
	if ( scratch->size < size ) 
	{
		CL_RefPrintf(
			PRINT_ALL,
			S_COLOR_YELLOW "Resizing image scratch buffer from %.2f MB to %.2f MB\n",
			(float)scratch->size / (1024.0f * 1024.0f),
			(float)size / (1024.0f * 1024.0f)
		);

		if ( scratch->buffer )
			R_Z_Free(scratch->buffer);

		scratch->buffer = (byte*)R_Z_Malloc( size, TAG_TEMP_WORKSPACE );
		scratch->size = size;
	}

	return scratch->buffer;
}

/*
================
R_ResampleRowScratch

The two column tables ResampleTexture walks. They live here rather than on its
stack because their length is the width of the widest texture the renderer will
accept, and that is no longer a number small enough to put on a stack: as fixed
arrays of 2048 they were the reason MAX_TEXTURE_SIZE was 2048.

Narrow on purpose. The scratch buffers are private to this file and should stay
that way; what the resampler needs is some bytes, not the allocator.
================
*/
byte *R_ResampleRowScratch( size_t size )
{
	return R_ImageScratchAlloc( &s_imageScratch.resampleRows, size );
}

void R_InitImageScratch(void) 
{
	Com_Memset( &s_imageScratch, 0, sizeof(s_imageScratch) );
}

static void R_FreeScratch( imageScratchBuffer_t* scratch )
{
	if ( scratch->buffer )
		R_Z_Free(scratch->buffer);

	scratch->buffer = nullptr;
	scratch->size = 0;
}

void R_DestroyImageScratch( void ) 
{
	R_FreeScratch( &s_imageScratch.upload );
	R_FreeScratch( &s_imageScratch.resample );
	R_FreeScratch( &s_imageScratch.mip );
	R_FreeScratch( &s_imageScratch.convert );
	R_FreeScratch( &s_imageScratch.resampleRows );

	Com_Memset( &s_imageScratch, 0, sizeof(s_imageScratch) );
}

void R_InitImagesPool( void )
{
    tr.images.capacity = IMAGE_POOL_INITIAL_CAPACITY;
    tr.images.count = 0;

    tr.images.items = (image_t**)R_Z_Malloc( sizeof(image_t*) * tr.images.capacity, TAG_IMAGE_T);
}

// Taking one image out of the bucket it is in. The whole table is memset in two
// places and until LOAD-07 nothing ever removed a single entry, because nothing
// ever destroyed a single image - it was all or nothing at a map change.
static int generateHashValue( const char *fname );

void R_ImageUnhash( const image_t *image )
{
	image_t	**prev;
	int		hash;

	if ( image == nullptr || image->imgName == nullptr ) {
		return;
	}

	hash = generateHashValue( image->imgName );

	for ( prev = &hashTable[hash]; *prev != nullptr; prev = &(*prev)->next ) {
		if ( *prev == image ) {
			*prev = image->next;
			return;
		}
	}
}

static void R_DestroyImagesPool( void )
{
	uint32_t i;

	for ( i = 0; i < tr.images.count; i++ ) {
		// A hole left by a map change that kept its pictures - Z_Free is not
		// obliged to accept a null and this list has them now.
		if ( tr.images.items[i] != nullptr ) {
			R_Z_Free( tr.images.items[i] );
		}
	}

	R_Z_Free( tr.images.items );

	tr.images.items = nullptr;
	tr.images.count = 0;
	tr.images.capacity = 0;

	// The pool owns the image_t blocks; the hash table only points at them, and
	// it is a file-static that nothing else clears until R_InitImages.
	Com_Memset( hashTable, 0, sizeof( hashTable ) );
}

static void R_AddImageToPool(image_t *image)
{
    if (tr.images.count >= tr.images.capacity)
    {
        // Doubling from zero is zero, and freeing a pool that was never
        // allocated reads a heap header at NULL minus its size.
        uint32_t new_capacity = tr.images.capacity ? ( tr.images.capacity * 2 )
                                                   : IMAGE_POOL_INITIAL_CAPACITY;

		CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "Resizing image pool from %u to %u entries\n", tr.images.capacity, new_capacity );

        image_t **new_items = (image_t**)R_Z_Malloc(sizeof(image_t*) * new_capacity, TAG_IMAGE_T);
		Com_Memset(new_items, 0, sizeof(*new_items) * new_capacity);

        if ( tr.images.items )
        {
            Com_Memcpy( new_items, tr.images.items, sizeof(image_t*) * tr.images.count );
            R_Z_Free(tr.images.items);
        }

        tr.images.items = new_items;
        tr.images.capacity = new_capacity;
    }

    image->index = tr.images.count;
    image->lastMapUsed = tr_mapLoadCount;
    tr.images.items[tr.images.count++] = image;
}

/*
=================
GetTextureMode
=================
*/
textureMode_t *GetTextureMode( const char *name )
{
	size_t i;

	for ( i = 0; i < ARRAY_LEN( modes ); i++ ) {
		if ( !Q_stricmp( modes[i].name, name ) ) {
			return &modes[i];
		}
	}

	return nullptr;
}

void vk_texture_mode( const char *string, const qboolean init ) {
	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	const textureMode_t *mode;
	image_t		*img;
	uint32_t	i;
	int			dropped;

	mode = GetTextureMode( string );

	if ( mode == nullptr ) {
		CL_RefPrintf( PRINT_ALL, "bad texture filter name '%s'\n", string );
		return;
	}

	gl_filter_min = mode->minimize;
	gl_filter_max = mode->maximize;

	if ( init ) {
		// AND THE CACHE IS RECORDED AS AGREEING, which it did not used to be.
		vk.samplers.filter_min = gl_filter_min;
		vk.samplers.filter_max = gl_filter_max;

		r_textureMode->modified = qfalse; // no need to do this a seccond time in tr_cmds
		return;
	}

	// AND THE ANISOTROPY, which is why this comparison has three terms now.
	if ( gl_filter_min == vk.samplers.filter_min
		&& gl_filter_max == vk.samplers.filter_max
		&& vk.anisotropy == vk.samplers.anisotropy ) {
		return;
	}

	vk_wait_idle();

	dropped = vk.samplers.count;
	vk_destroy_samplers();

	vk.samplers.filter_min = gl_filter_min;
	vk.samplers.filter_max = gl_filter_max;
	vk.samplers.anisotropy = vk.anisotropy;

	// EVERY IMAGE, and not only the mipmapped ones, and the images BEFORE the
	// attachments.
	for ( i = 0; i < tr.images.count; i++ ) {
		img = tr.images.items[i];

		// A hole left by a map change - see R_DropGeneratedImages.
		if ( img == nullptr || img->descriptor_set == VK_NULL_HANDLE ) {
			continue;
		}

		vk_update_descriptor_set( img,
			( img->flags & IMGFLAG_MIPMAP ) ? qtrue : qfalse );
	}

	vk_update_attachment_descriptors();

	// SAID OUT LOUD, because the line vk_set_anisotropy prints is a report on
	// the CVARS and this is a report on what happened to the renderer.
	CL_RefPrintf( PRINT_ALL, "samplers: dropped %i, rebuilt %i, filtering %s at %dx\n",
		dropped, vk.samplers.count, mode->name, (int)vk.anisotropy );
}

static int generateHashValue( const char *fname )
{
    uint32_t i = 0;
    int	hash = 0;

    while (fname[i] != '\0') {
        char letter = tolower(fname[i]);
        if (letter == '.') break;		// don't include extension
        if (letter == '\\') letter = '/';	// damn path names
        hash += (long)(letter) * (i + 119);
        i++;
    }
    hash &= (FILE_HASH_SIZE - 1);
    return hash;
}

size_t cstrlen( const char *str )
{
    const char *s;

    for (s = str; *s; ++s)
        ;
    return (s - str);
}

// Loads a HDR image from file.
void R_LoadHDRImage( const char* filename, byte** data, int* width, int* height )
{
	byte* buf = nullptr;

	// x, y AND n WERE UNINITIALISED, AND width/height ARE COPIED FROM THEM
	// UNCONDITIONALLY. Measured against this tree's own stb_image.h, on 64
	// bytes that are not a picture: it returns NULL and writes none of the
	// three. So every refused .hdr handed the caller two undefined values.
	int x = 0, y = 0, n = 0;
	*data = nullptr;
	int len = FS_ReadFile(filename, (void**)&buf);
	if (len <= 0 || buf == nullptr)
	{
		if (width)
			*width = 0;
		if (height)
			*height = 0;
		return;
	}
	stbi_set_flip_vertically_on_load(0);
	*data = (byte*)stbi_loadf_from_memory(buf, len, &x, &y, &n, 3);

	FS_FreeFile(buf);

	// A BRANCH THAT COULD NOT BE FALSE. `data` is the OUT parameter, and it was
	// dereferenced one line above - if it were null the process would already
	// be gone. So this was a tautology, and the message under it, which is the
	// only thing in the engine that names the .hdr that failed and why, was
	// never printed once. The question was about *data.
	if (!*data)
		CL_RefPrintf(PRINT_DEVELOPER, "R_LoadHDRImage(%s) failed: %s\n", filename, stbi_failure_reason());

	if (width)
		*width = (*data) ? x : 0;

	if (height)
		*height = (*data) ? y : 0;

}

void vk_destroy_samplers( void )
{
	int i;

	for ( i = 0; i < vk.samplers.count; i++ ) {
		vkDestroySampler( vk.device, vk.samplers.handle[i], nullptr );
		memset( &vk.samplers.def[i], 0x0, sizeof( vk.samplers.def[i] ) );
		vk.samplers.handle[i] = VK_NULL_HANDLE;
	}

	vk.samplers.count = 0;
}

static df3::vk_sampler::GlFilter GlConstToSamplerFilter( int glConst, const char *role ) {
	using df3::vk_sampler::GlFilter;
	switch ( glConst ) {
		case GL_NEAREST:                return GlFilter::Nearest;
		case GL_LINEAR:                 return GlFilter::Linear;
		case GL_NEAREST_MIPMAP_NEAREST: return GlFilter::NearestMipmapNearest;
		case GL_LINEAR_MIPMAP_NEAREST:  return GlFilter::LinearMipmapNearest;
		case GL_NEAREST_MIPMAP_LINEAR:  return GlFilter::NearestMipmapLinear;
		case GL_LINEAR_MIPMAP_LINEAR:   return GlFilter::LinearMipmapLinear;
		default:
			Com_Error( ERR_FATAL, "vk_find_sampler: invalid %s", role );
	}
}

static int SamplerFilterToGlConst( df3::vk_sampler::GlFilter f ) noexcept {
	using df3::vk_sampler::GlFilter;
	switch ( f ) {
		case GlFilter::Nearest:              return GL_NEAREST;
		case GlFilter::Linear:               return GL_LINEAR;
		case GlFilter::NearestMipmapNearest: return GL_NEAREST_MIPMAP_NEAREST;
		case GlFilter::LinearMipmapNearest:  return GL_LINEAR_MIPMAP_NEAREST;
		case GlFilter::NearestMipmapLinear:  return GL_NEAREST_MIPMAP_LINEAR;
		case GlFilter::LinearMipmapLinear:
		default:                             return GL_LINEAR_MIPMAP_LINEAR;
	}
}

VkSampler vk_find_sampler( const Vk_Sampler_Def *def ) {
	VkSamplerAddressMode address_mode;
	VkSamplerCreateInfo desc;
	VkSampler sampler;
	float maxLod;
	int i;

	// Look for sampler among existing samplers.
	for ( i = 0; i < vk.samplers.count; i++ ) {
		const Vk_Sampler_Def *cur_def = &vk.samplers.def[i];
		if( memcmp( cur_def, def, sizeof( *def ) ) == 0 )
		{
			return vk.samplers.handle[i];
		}
	}

	// Create new sampler.
	if (vk.samplers.count >= MAX_VK_SAMPLERS) {
		Com_Error(ERR_DROP, "vk_find_sampler: MAX_VK_SAMPLERS hit\n");
	}

	address_mode = def->address_mode;

	if ( def->gl_mag_filter != GL_NEAREST && def->gl_mag_filter != GL_LINEAR ) {
		Com_Error( ERR_FATAL, "vk_find_sampler: invalid gl_mag_filter" );
	}
	const df3::vk_sampler::GlFilter glMag = GlConstToSamplerFilter( def->gl_mag_filter, "gl_mag_filter" );
	const df3::vk_sampler::GlFilter glMin = GlConstToSamplerFilter( def->gl_min_filter, "gl_min_filter" );

	// vk.anisotropy and not the two cvars, and that is what makes the
	// setting changeable at all: vk_set_anisotropy works the answer out
	// once - the player's ask, the device's ceiling and the switch - and
	// this reads it.
	const df3::vk_sampler::ResolvedVkSampler pol = df3::vk_sampler::ResolveVkSamplerParams(
		glMag, glMin, def->noAnisotropy != qfalse, vk.anisotropy );

	maxLod = pol.clampLodSingleMip ? 0.25f : vk.maxLod;
	if (def->max_lod_1_0) {
		maxLod = 1.0f;
	}

	desc.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.magFilter = ( pol.magFilter == df3::vk_sampler::FilterMode::Nearest ) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
	desc.minFilter = ( pol.minFilter == df3::vk_sampler::FilterMode::Nearest ) ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
	desc.mipmapMode = ( pol.mipmapMode == df3::vk_sampler::MipmapMode::Nearest )
		? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
	desc.addressModeU = address_mode;
	desc.addressModeV = address_mode;
	desc.addressModeW = address_mode;
	desc.mipLodBias = 0.0f;
	desc.anisotropyEnable = pol.anisotropyEnable ? VK_TRUE : VK_FALSE;
	desc.maxAnisotropy = pol.maxAnisotropy;

	desc.compareEnable = VK_FALSE;
	desc.compareOp = VK_COMPARE_OP_ALWAYS;
	desc.minLod = 0.0f;
	desc.maxLod = (maxLod == vk.maxLod) ? VK_LOD_CLAMP_NONE : maxLod;
	desc.borderColor = def->whiteBorder
		? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
	desc.unnormalizedCoordinates = VK_FALSE;
	VK_CHECK(vkCreateSampler(vk.device, &desc, nullptr, &sampler));
	VK_SET_OBJECT_NAME(sampler, va("image sampler %i", vk.samplers.count), VK_DEBUG_REPORT_OBJECT_TYPE_SAMPLER_EXT);

	vk.samplers.def[vk.samplers.count] = *def;
	vk.samplers.handle[vk.samplers.count] = sampler;
	vk.samplers.count++;

	return sampler;
}

uint32_t vk_find_memory_type_lazy( uint32_t memory_type_bits, VkMemoryPropertyFlags properties, 
	VkMemoryPropertyFlags *outprops ) {
    VkPhysicalDeviceMemoryProperties memory_properties;
    uint32_t i;

    vkGetPhysicalDeviceMemoryProperties(vk.physical_device, &memory_properties);

    for (i = 0; i < memory_properties.memoryTypeCount; i++) {
        if ((memory_type_bits & (1 << i)) != 0 && (memory_properties.memoryTypes[i].propertyFlags & properties) == properties) {
            if (outprops) {
                *outprops = memory_properties.memoryTypes[i].propertyFlags;
            }
            return i;
        }
    }

    return ~0U;

}

uint32_t vk_find_memory_type( uint32_t memory_type_bits, VkMemoryPropertyFlags properties )
{
    VkPhysicalDeviceMemoryProperties memory_properties;
    uint32_t i;

    vkGetPhysicalDeviceMemoryProperties(vk.physical_device, &memory_properties);

    for (i = 0; i < memory_properties.memoryTypeCount; i++) {
        if ((memory_type_bits & (1 << i)) != 0 &&
            (memory_properties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    Com_Error(ERR_FATAL, "Vulkan: failed to find matching memory type with requested properties");
}

static qboolean RawImage_HasAlpha( const byte *scan, const int numPixels )
{
	int i;

	if (!scan)
		return qtrue;

	for (i = 0; i < numPixels; i++)
	{
		if (scan[i * 4 + 3] != 255)
		{
			return qtrue;
		}
	}

	return qfalse;
}

// Was inside an #if 0 that also disabled the buffer-barrier helper below. The
// two are unrelated, and this one has callers - three in vk_normalmap.cpp -
// which a Linux shared library link happily leaves unresolved.
void vk_submit_image_barrier( VkCommandBuffer cb, const VkImageMemoryBarrier2 *barrier )
{
	VkDependencyInfo dependency;
	Com_Memset( &dependency, 0, sizeof( dependency ) );
	dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	dependency.imageMemoryBarrierCount = 1;
	dependency.pImageMemoryBarriers = barrier;

	vkCmdPipelineBarrier2( cb, &dependency );
}

/*
=================
vk_record_mip_layout_transition

One mip level of a colour image between the two transfer layouts. Building a mip
chain needs exactly this and nothing more: the level being read has to be a
transfer source while the level being written is still a transfer destination,
which the whole-image transition next door cannot express.
=================
*/
void vk_record_mip_layout_transition( VkCommandBuffer cmdBuf, VkImage image, uint32_t level,
	VkImageLayout old_layout, VkImageLayout new_layout )
{
	VkImageMemoryBarrier2	barrier;
	VkDependencyInfo		dependency;

	Com_Memset( &barrier, 0, sizeof( barrier ) );

	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
	barrier.srcAccessMask = ( old_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL )
		? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_TRANSFER_READ_BIT;
	barrier.dstAccessMask = ( new_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL )
		? VK_ACCESS_2_TRANSFER_WRITE_BIT : VK_ACCESS_2_TRANSFER_READ_BIT;
	barrier.oldLayout = old_layout;
	barrier.newLayout = new_layout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	barrier.subresourceRange.baseMipLevel = level;
	barrier.subresourceRange.levelCount = 1;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	Com_Memset( &dependency, 0, sizeof( dependency ) );
	dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	dependency.imageMemoryBarrierCount = 1;
	dependency.pImageMemoryBarriers = &barrier;

	vkCmdPipelineBarrier2( cmdBuf, &dependency );
}

void vk_record_image_layout_transition( VkCommandBuffer cmdBuf, VkImage image, 
	VkImageAspectFlags image_aspect_flags, 
	VkImageLayout old_layout, VkImageLayout new_layout, uint32_t src_stage_override, uint32_t dst_stage_override )
{
	VkImageMemoryBarrier2 barrier;
	VkPipelineStageFlags2 src_stage, dst_stage;

	Com_Memset( &barrier, 0, sizeof( barrier ) );

	switch ( old_layout ) {
		case VK_IMAGE_LAYOUT_UNDEFINED:
			if ( src_stage_override != 0 )
				src_stage = src_stage_override;
			else
				src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
			barrier.srcAccessMask = VK_ACCESS_NONE;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
			src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
			src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
			src_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
			src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.srcAccessMask = VK_ACCESS_NONE;
			break;
		case VK_IMAGE_LAYOUT_GENERAL:
			// For old layout = GENERAL, we assume compute shader write/read access.
			src_stage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
			barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
			break;
		// The two depth layouts. Needed since the depth buffer became something
		// that can be read as a texture between passes - see vk_depth_resolve.
		// The wait is on LATE fragment tests because that is where the last
		// write to a depth attachment happens, and on the whole fragment stage
		// on the way back because a shader that has just read it may still be
		// running.
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
			src_stage = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
			barrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
			src_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
			break;
		default:
			Com_Error( ERR_DROP, "unsupported old layout %i", old_layout );
	}

	switch ( new_layout ) {
		case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
			barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
			barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
			dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.dstAccessMask = VK_ACCESS_NONE;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
			barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
			break;
		case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
			dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
			break;
		case VK_IMAGE_LAYOUT_GENERAL:
			// For new layout = GENERAL, allow compute shader read/write.
			dst_stage = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
			barrier.dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
			break;
		default:
			Com_Error( ERR_DROP, "unsupported new layout %i", new_layout);
	}

	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	barrier.srcStageMask = src_stage;
	barrier.dstStageMask = dst_stage;
	barrier.oldLayout = old_layout;
	barrier.newLayout = new_layout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = image_aspect_flags;
	barrier.subresourceRange.baseMipLevel = 0;
	barrier.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;


	VkDependencyInfo dependency;
	Com_Memset( &dependency, 0, sizeof( dependency ) );
	dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	dependency.imageMemoryBarrierCount = 1;
	dependency.pImageMemoryBarriers = &barrier;

	vkCmdPipelineBarrier2( cmdBuf, &dependency );
}

static void vk_clear_cube_color( image_t *image, VkClearColorValue color ) 
{
	VkCommandBuffer			command_buffer;
	VkImageSubresourceRange desc;

	desc.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
	desc.baseMipLevel   = 0;
	desc.levelCount     = VK_REMAINING_MIP_LEVELS; //6
	desc.baseArrayLayer = 0;
	desc.layerCount     = VK_REMAINING_ARRAY_LAYERS; //image->layers;

	command_buffer = vk_begin_command_buffer();

	vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_UNDEFINED, 
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		0, 0 );

	vkCmdClearColorImage( command_buffer, image->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &color, 1, &desc );	
		
	vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0, 0 );

	vk_end_command_buffer( command_buffer, __func__ );	
}

static void vk_upload_cube( image_t *image ) {

	image->uploadWidth = image->uploadHeight = image->width;
	image->layers = 6;

	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	const uint32_t numMips = ( image->flags & IMGFLAG_MIPMAP )
		? ( static_cast<uint32_t>( floor( log2( image->width ) ) ) + 1 )
		: 1u;
	image->mipLevels = numMips;

	vk_create_image( image, image->width, image->height, numMips );
	vk_clear_cube_color( image, { 1.0, 1.0, 1.0, 1.0 } );
}

void vk_upload_image( image_t *image, byte *pic ) {

	if ( vk.device == VK_NULL_HANDLE ) {
		image->uploadWidth = image->width;
		image->uploadHeight = image->height;
		image->layers = 1;
		image->mipLevels = 1;
		return;
	}

	Image_Upload_Data upload_data;
	int w, h;

	vk_generate_image_upload_data( image, pic, &upload_data );

	w = upload_data.base_level_width;
	h = upload_data.base_level_height;

	image->uploadWidth = w;
	image->uploadHeight = h;
	image->layers = 1;
	image->mipLevels = upload_data.mip_levels;

	vk_create_image( image, w, h, upload_data.mip_levels );
	vk_upload_image_data( image, 0, 0, w, h, upload_data.mip_levels, upload_data.buffer, upload_data.buffer_size, qfalse );

	//R_Hunk_FreeTempMemory( upload_data.buffer );
	//upload_data.buffer = NULL;
}

// How many uploads landed in the image that was already there, and how many had
// to build it again because the answer moved between the two halves.
static int	tr_fillPrepared;
static int	tr_fillRebuilt;

// FILLING AN IMAGE THAT ALREADY EXISTS - LOAD-01.
void vk_upload_image_prepared( image_t *image, byte *pic ) {

	Image_Upload_Data upload_data;
	int w, h;

	vk_generate_image_upload_data( image, pic, &upload_data );

	w = upload_data.base_level_width;
	h = upload_data.base_level_height;

	if ( image->handle == VK_NULL_HANDLE ||
		(int)image->uploadWidth != w ||
		(int)image->uploadHeight != h ||
		(int)image->mipLevels != upload_data.mip_levels ||
		image->layers != 1 )
	{
		tr_fillRebuilt++;

		image->uploadWidth = w;
		image->uploadHeight = h;
		image->layers = 1;
		image->mipLevels = upload_data.mip_levels;

		vk_create_image( image, w, h, upload_data.mip_levels );
	}
	else
	{
		tr_fillPrepared++;
	}

	vk_upload_image_data( image, 0, 0, w, h, upload_data.mip_levels,
		upload_data.buffer, upload_data.buffer_size, qfalse );
}

void R_ImageFillReport( int *prepared, int *rebuilt )
{
	*prepared = tr_fillPrepared;
	*rebuilt = tr_fillRebuilt;
	tr_fillPrepared = 0;
	tr_fillRebuilt = 0;
}

static int R_CalcUploadSize(
	int width,
	int height,
	qboolean mipmap,
	int bytesPerPixel)
{
	int total = 0;

	while (1)
	{
		total += width * height * bytesPerPixel;

		if (!mipmap || (width == 1 && height == 1))
			break;

		width >>= 1;
		height >>= 1;

		if (width < 1) width = 1;
		if (height < 1) height = 1;
	}

	return total;
}

// WHAT HAPPENS TO A PICTURE AFTER IT IS DECODED, and it is the second half of the
// same nine seconds.
static int64_t	tr_upNs;
static int64_t	tr_upResampleNs;
static int64_t	tr_upColorShiftNs;
static int64_t	tr_upMipNs;
static int64_t	tr_upCopyNs;
static int		tr_upCalls;
static int		tr_upKtx2;
static int		tr_upLevels;

// Does the plan's closed-form level count match the loop that writes the
// levels? Reported beside the rest of the upload cost. "wrong" has to be zero:
// the pipeline hands this number to vk_create_image before a single level
// exists. See R_ImagePlanUpload.
static int		tr_planLevelsChecked;
static int		tr_planLevelsWrong;

#define	DF3_UP_BEGIN( var )		const int64_t var = Sys_Nanoseconds()
#define	DF3_UP_END( var, acc )	acc += Sys_Nanoseconds() - ( var )

static void R_UploadCostLine( const char *what, int64_t ns )
{
	if ( ns <= 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL, "  %-12s %5i ms\n", what, (int)( ns / 1000000 ) );
}

void R_ImageUploadCostReport( void )
{
	if ( tr_upCalls <= 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL, "image prepare: %i picture(s), %i ms, %i mip level(s), "
		"%i ktx2 direct\n",
		tr_upCalls, (int)( tr_upNs / 1000000 ), tr_upLevels, tr_upKtx2 );

	R_UploadCostLine( "resample", tr_upResampleNs );
	R_UploadCostLine( "colorshift", tr_upColorShiftNs );
	R_UploadCostLine( "mipmap", tr_upMipNs );

	// The "lightscale" line stood here and is gone with the pass it timed -
	// MAT-01. Runtime BC3 compression (stb_dxt.h) is gone with AST-35.
	R_UploadCostLine( "copy out", tr_upCopyNs );

	// AND WHETHER THE PLAN AGREED WITH THE UPLOAD - LOAD-01. "wrong" has to be
	// zero: the pipeline creates the VkImage from the planned level count
	// before a single level has been written.
	if ( tr_planLevelsChecked > 0 ) {
		CL_RefPrintf( PRINT_ALL,
			"  %-12s %i plan(s) agreed, %i DISAGREED\n",
			"levels", tr_planLevelsChecked - tr_planLevelsWrong, tr_planLevelsWrong );
	}

	tr_planLevelsChecked = 0;
	tr_planLevelsWrong = 0;

	tr_upNs = 0;
	tr_upResampleNs = 0;
	tr_upColorShiftNs = 0;
	tr_upMipNs = 0;
	tr_upCopyNs = 0;
	tr_upCalls = 0;
	tr_upKtx2 = 0;
	tr_upLevels = 0;
}

// THE SIZE AND THE FORMAT OF A PICTURE BEFORE THE PICTURE - LOAD-01.
qboolean R_ImagePlanUpload( const image_t *image, const byte *pic,
	qboolean pixelsDeferred, imagePlan_t *plan )
{
	const qboolean	mipmap = ( image->flags & IMGFLAG_MIPMAP ) ? qtrue : qfalse;
	qboolean		picmip = ( image->flags & IMGFLAG_PICMIP ) ? qtrue : qfalse;
	const int		width = image->width;
	const int		height = image->height;
	int				scaled_width, scaled_height;
	int				levels;

	Com_Memset( plan, 0, sizeof( *plan ) );

	if ( r_smartpicmip && r_smartpicmip->integer &&
		 Q_stricmpn( image->imgName, "textures/", 9 ) &&
		 Q_stricmpn( image->imgName, "texture/", 8 ) )
		picmip = qfalse;

	// EQUALITY, not a bitwise AND.
	plan->srcBytesPerPixel = ( image->internalFormat == VK_FORMAT_R16G16B16A16_SFLOAT ) ? 8 : 4;
	plan->bytesPerPixel = plan->srcBytesPerPixel;
	plan->compressed = qfalse;

	if ( image->flags & IMGFLAG_NOSCALE ) {
		scaled_width = width;
		scaled_height = height;
	}
	else {
		for ( scaled_width = 1; scaled_width < width; scaled_width <<= 1 );
		for ( scaled_height = 1; scaled_height < height; scaled_height <<= 1 );

		if ( r_roundImagesDown->integer && scaled_width > width )
			scaled_width >>= 1;

		if ( r_roundImagesDown->integer && scaled_height > height )
			scaled_height >>= 1;
	}

	if ( picmip && ( tr.mapLoading || r_nomip->integer == 0 ) ) {
		scaled_width >>= r_picmip->integer;
		scaled_height >>= r_picmip->integer;
	}

	if ( scaled_width < 1 )
		scaled_width = 1;

	if ( scaled_height < 1 )
		scaled_height = 1;

	if ( !( image->flags & IMGFLAG_LIGHTMAP ) ) {
		while ( scaled_width > glConfig.maxTextureSize || scaled_height > glConfig.maxTextureSize ) {
			scaled_width >>= 1;
			scaled_height >>= 1;
		}
	}

	plan->scaledWidth = scaled_width;
	plan->scaledHeight = scaled_height;

	if ( r_texturebits->integer > 16 || r_texturebits->integer == 0 || ( image->flags & IMGFLAG_LIGHTMAP ) ) {
		const qboolean	isLightmapFormat =
			( image->internalFormat > 0 && ( image->flags & IMGFLAG_LIGHTMAP ) ) ? qtrue : qfalse;
		const qboolean	isLinear =
			( image->flags & ( IMGFLAG_LINEAR | IMGFLAG_LIGHTMAP | IMGFLAG_STORAGE ) ) ? qtrue : qfalse;

		// AST-35: Runtime BC3 compression (stb_dxt.h) removed. Uncompressed
		// images upload as RGBA8/SRGB/lightmap; BCn-compressed textures arrive
		// pre-compressed from .ktx2 via R_CreateImageFromKtx2.
		if ( isLightmapFormat )
			plan->format = image->internalFormat;
		else if ( isLinear )
			plan->format = VK_FORMAT_R8G8B8A8_UNORM;
		else
			plan->format = VK_FORMAT_R8G8B8A8_SRGB;
	}
	else {
		// THE ONE ANSWER THAT IS IN THE PIXELS. See the note above.
		if ( pixelsDeferred ) {
			return qfalse;
		}

		plan->format = RawImage_HasAlpha( pic, width * height ) ?
			VK_FORMAT_B4G4R4A4_UNORM_PACK16 :
			VK_FORMAT_A1R5G5B5_UNORM_PACK16;

		plan->bytesPerPixel = 2;
	}

	// The larger of the two, so neither the copy in nor the copy out leaves the
	// buffer. This is the line the crash was missing.
	plan->scratchBytesPerPixel = MAX( plan->srcBytesPerPixel, plan->bytesPerPixel );

	// HOW MANY LEVELS THE UPLOAD WILL WRITE, worked out from the largest side
	// rather than by walking both of them down.
	if ( pic == nullptr && !pixelsDeferred ) {
		levels = 1;
	}
	else if ( !mipmap ) {
		levels = 1;
	}
	else {
		int m = MAX( scaled_width, scaled_height );

		for ( levels = 1; m > 1; m >>= 1 ) {
			levels++;
		}
	}

	plan->mipLevels = levels;

	return qtrue;
}

// The plan's level count against the one the loops just wrote. Called on both
// ways out of the generator, because a blank upload is a level count too.
static void R_ImagePlanLevelsAgree( const image_t *image, const imagePlan_t *plan,
	const Image_Upload_Data *upload_data )
{
	tr_planLevelsChecked++;

	if ( plan->mipLevels == upload_data->mip_levels ) {
		return;
	}

	tr_planLevelsWrong++;

	// Loud, and every time. LOAD-01 gives this number to vk_create_image before
	// any level exists, and a VkImage made with the wrong mipLevels is not a
	// picture that looks slightly worse, it is a copy that walks off the end of
	// the image.
	CL_RefPrintf( PRINT_WARNING,
		"image upload plan disagrees for \"%s\": planned %i mip level(s), "
		"the upload wrote %i\n",
		image->imgName, plan->mipLevels, upload_data->mip_levels );
}

void vk_generate_image_upload_data(image_t* image, byte* data, Image_Upload_Data* upload_data)
{
	DF3_UP_BEGIN( df3Whole );
	imagePlan_t plan;
	qboolean mipmap = (image->flags & IMGFLAG_MIPMAP) ? qtrue : qfalse;

	byte* resampled_buffer = nullptr;
	byte* mip_buffer = nullptr;

	int scaled_width, scaled_height;
	int width = image->width;
	int height = image->height;

	int mip_level_size;
	int miplevel;

	int	srcBytesPerPixel;
	int	bytesPerPixel;
	int	scratchBytesPerPixel;
	int write_offset = 0;

	// Never qfalse here: pixelsDeferred is qfalse, so the one branch that needs
	// the pixels has them - or has a NULL, which is an answer.
	R_ImagePlanUpload( image, data, qfalse, &plan );

	scaled_width = plan.scaledWidth;
	scaled_height = plan.scaledHeight;
	srcBytesPerPixel = plan.srcBytesPerPixel;
	bytesPerPixel = plan.bytesPerPixel;
	scratchBytesPerPixel = plan.scratchBytesPerPixel;

	image->internalFormat = plan.format;

	upload_data->base_level_width = scaled_width;
	upload_data->base_level_height = scaled_height;

	upload_data->buffer_size = R_CalcUploadSize(
		scaled_width,
		scaled_height,
		mipmap,
		bytesPerPixel);

	upload_data->buffer = R_ImageScratchAlloc(
		&s_imageScratch.upload,
		MAX(upload_data->buffer_size, IMAGE_UPLOAD_SCRATCH_MIN)
	);

	if (data == nullptr) {
		Com_Memset(upload_data->buffer, 0, upload_data->buffer_size);
		upload_data->mip_levels = 1;
		// The counters are deliberately NOT touched here, as they never were:
		// "image prepare" counts pictures that were prepared, and a blank
		// upload is a memset. Adding them would move a measured number for a
		// reason that has nothing to do with the work.
		R_ImagePlanLevelsAgree( image, &plan, upload_data );
		return;
	}

	// ResampleTexture, R_MipMap and RawImage_HasAlpha all walk their buffer as
	// unsigned int per pixel.
	if ( srcBytesPerPixel != 4 &&
		( ( scaled_width != width || scaled_height != height ) || mipmap ||
		  ( image->flags & IMGFLAG_COLORSHIFT ) ) )
	{
		CL_RefPrintf( PRINT_WARNING, "%s is %i bytes per pixel and asks for scaling, "
			"mipmaps or a colour shift; none of those know about anything but four\n",
			image->imgName, srcBytesPerPixel );
	}

	if ((scaled_width != width || scaled_height != height) && data) {
		resampled_buffer = R_ImageScratchAlloc(
			&s_imageScratch.resample,
			MAX(scaled_width * scaled_height * scratchBytesPerPixel, IMAGE_RESAMPLE_SCRATCH_MIN)
		);

		{
			DF3_UP_BEGIN( t );
			ResampleTexture((unsigned*)data, width, height, (unsigned*)resampled_buffer, scaled_width, scaled_height);
			DF3_UP_END( t, tr_upResampleNs );
		}

		mip_buffer = resampled_buffer;
	}
	else {
		// Four here, hardcoded, was the crash. A 2048x2048 HDR lightmap is eight
		// bytes a pixel and thirty-two megabytes; the scratch was allocated at
		// sixteen and the copy OUT of it, further down, is sized by
		// bytesPerPixel and asks for all thirty-two. Sixteen megabytes past the
		// end of a mapping is an access violation, which is what a real map
		// with external HDR lightmaps did on the first attempt to load it.
		// A smaller lightmap would have landed inside the heap and corrupted it
		// silently instead.
		mip_buffer = R_ImageScratchAlloc(
			&s_imageScratch.mip,
			scaled_width * scaled_height * scratchBytesPerPixel
		);

		{
			DF3_UP_BEGIN( t );
			Com_Memcpy(mip_buffer, data, scaled_width * scaled_height * srcBytesPerPixel);
			DF3_UP_END( t, tr_upResampleNs );
		}
	}

	width = scaled_width;
	height = scaled_height;

	if (image->flags & IMGFLAG_COLORSHIFT) {
		byte* p = mip_buffer;
		int i, n = width * height;
		DF3_UP_BEGIN( t );

		for (i = 0; i < n; i++, p += 4)
			R_ColorShiftLightingBytes(p, p, qfalse);

		DF3_UP_END( t, tr_upColorShiftNs );
	}

	while (width > scaled_width || height > scaled_height) {
		{
			DF3_UP_BEGIN( t );
			R_MipMap(mip_buffer, mip_buffer, width, height);
			DF3_UP_END( t, tr_upMipNs );
		}

		width >>= 1;
		if (width < 1)
			width = 1;

		height >>= 1;
		if (height < 1)
			height = 1;
	}

	{
		mip_level_size = scaled_width * scaled_height * bytesPerPixel;

		DF3_UP_BEGIN( t );
		Com_Memcpy(&upload_data->buffer[write_offset], mip_buffer, mip_level_size);
		DF3_UP_END( t, tr_upCopyNs );
	}

	write_offset += mip_level_size;
	tr_upLevels++;

	miplevel = 0;

	if (mipmap) {
		while (scaled_width > 1 || scaled_height > 1) {
			{
				DF3_UP_BEGIN( t );
				R_MipMap(mip_buffer, mip_buffer, scaled_width, scaled_height);
				DF3_UP_END( t, tr_upMipNs );
			}

			scaled_width >>= 1;
			if (scaled_width < 1)
				scaled_width = 1;

			scaled_height >>= 1;
			if (scaled_height < 1)
				scaled_height = 1;

			miplevel++;

			if (r_colorMipLevels->integer) {
				R_BlendOverTexture(mip_buffer, scaled_width * scaled_height, miplevel);
			}

			{
				mip_level_size = scaled_width * scaled_height * bytesPerPixel;

				DF3_UP_BEGIN( t );
				Com_Memcpy(&upload_data->buffer[write_offset], mip_buffer, mip_level_size);
				DF3_UP_END( t, tr_upCopyNs );
			}

			write_offset += mip_level_size;
			tr_upLevels++;

			if (scaled_width == 1 && scaled_height == 1)
				break;
		}
	}

	upload_data->buffer_size = write_offset;
	upload_data->mip_levels = miplevel + 1;

	R_ImagePlanLevelsAgree( image, &plan, upload_data );

	tr_upCalls++;
	DF3_UP_END( df3Whole, tr_upNs );
}

// A file-static VkCommandBuffer used to sit here, and nothing read it: every
// use in this file goes through vk.staging_command_buffer.
void vk_clean_staging_buffer( void )
{
	vk_destroy_buffer_memory( &vk.staging_buffer.handle, &vk.staging_buffer.allocation );

	vk.staging_buffer.ptr = nullptr;
	vk.staging_buffer.size = 0;
	vk.staging_buffer.offset = 0;
}

// WHAT THE GPU WAS DOING WHEN IT DIED
#define VK_STAGING_NOTES 16

static char        vk_staging_note_text[VK_STAGING_NOTES][MAX_QPATH];
static int         vk_staging_note_size[VK_STAGING_NOTES];
static uint32_t    vk_staging_note_head;

void vk_staging_note( const char *what, int size )
{
	// Copied rather than kept by pointer. One of these names comes from va(),
	// whose buffer rotates, and an image name belongs to an image_t that a map
	// change can free - and a diagnostic that reads freed memory while
	// explaining a crash is not a diagnostic.
	Q_strncpyz( vk_staging_note_text[vk_staging_note_head % VK_STAGING_NOTES],
		what ? what : "?", MAX_QPATH );
	vk_staging_note_size[vk_staging_note_head % VK_STAGING_NOTES] = size;
	vk_staging_note_head++;
}

void vk_staging_report( void )
{
	uint32_t i, n;

	if ( vk_staging_note_head == 0 ) {
		CL_RefPrintf( PRINT_ALL, "no uploads recorded yet\n" );
		return;
	}

	n = ( vk_staging_note_head < VK_STAGING_NOTES )
		? vk_staging_note_head : VK_STAGING_NOTES;

	CL_RefPrintf( PRINT_ALL, "last %u upload(s), oldest first, the last one was in flight:\n", n );

	for ( i = n; i > 0; i-- ) {
		const uint32_t at = ( vk_staging_note_head - i ) % VK_STAGING_NOTES;

		CL_RefPrintf( PRINT_ALL, "  %s (%d bytes)\n",
			vk_staging_note_text[at], vk_staging_note_size[at] );
	}
}

// THE FENCE HAS ONE OWNER AT A TIME, and this is the only place that says so.
static void vk_wait_aux_fence( void )
{
	if ( !vk.stagingValue ) {
		return;
	}

	vk_timeline_wait( vk.stagingValue, __func__, vk_staging_report );
	vk.stagingValue = 0;
}

static qboolean vk_wait_staging_buffer( void )
{
	if ( !vk.stagingValue ) {
		return qfalse;
	}

	vk_timeline_wait( vk.stagingValue, __func__, vk_staging_report );
	VK_CHECK( vkResetCommandBuffer( vk.staging_command_buffer, 0 ) );
	vk.staging_buffer.offset = 0; // FIXME: is this correct?
	vk.stagingValue = 0;
	return qtrue;
}


// Without the queue every upload was already submitted and waited on where it
// was made, so there is nothing outstanding and the offset never leaves zero -
// which is what the first test below reads. The call sites stay unconditional on
// purpose: they mean "make sure the uploads are visible", which is true either
// way, and a control flow written twice is a control flow where one copy rots.
// HOW OFTEN THIS HAPPENS, AND WHAT IT COSTS.
int64_t	vk_stagingFlushNs;
int		vk_stagingFlushes;
int		vk_stagingFlushWaits;
int		vk_stagingFlushKB;

void vk_staging_cost_report( void )
{
	if ( vk_stagingFlushes == 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL,
		"staging flushes: %i, %i of them waited, %i ms, %i.%01i MB\n",
		vk_stagingFlushes, vk_stagingFlushWaits,
		(int)( vk_stagingFlushNs / 1000000 ),
		vk_stagingFlushKB / 1024, ( ( vk_stagingFlushKB % 1024 ) * 10 ) / 1024 );

	vk_stagingFlushNs = 0;
	vk_stagingFlushes = 0;
	vk_stagingFlushWaits = 0;
	vk_stagingFlushKB = 0;
}

void vk_flush_staging_buffer( qboolean final )
{
	const int64_t	flushStarted = Sys_Nanoseconds();

	if ( vk.staging_buffer.offset == 0 ) {
		return;
	}

	//CL_RefPrintf( PRINT_WARNING, S_COLOR_CYAN ">>> flush %i bytes (final=%i)<<<\n", (int)vk.staging_buffer.offset, final );

	vk_stagingFlushes++;
	vk_stagingFlushKB += (int)( vk.staging_buffer.offset / 1024 );
	if ( !final ) {
		vk_stagingFlushWaits++;
	}

	vk.staging_buffer.offset = 0;

	VK_CHECK( vkEndCommandBuffer( vk.staging_command_buffer ) );

	// THE BATCH GOES AFTER EVERYTHING ALREADY SUBMITTED - RG-07.
	vk_wait_aux_fence();

	{
		const uint64_t	value = vk_queue_submit( vk.staging_command_buffer, nullptr, nullptr, 0, nullptr, 0,
			vk.timelineValue, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );

		vk.uploadValue = value;

		if ( final ) {
			// Handed to the frame: vk_end_frame waits for uploadValue on the GPU,
			// and the next batch waits for it on the CPU through stagingValue.
			vk.stagingValue = value;
		} else {
			// Another upload is about to be recorded into this command buffer,
			// so this one has to be finished first.
			vk_timeline_wait( value, __func__, vk_staging_report );
			vk.stagingValue = 0;
			VK_CHECK( vkResetCommandBuffer( vk.staging_command_buffer, 0 ) );
		}
	}
	vk_stagingFlushNs += Sys_Nanoseconds() - flushStarted;
}

// A buffer upload put through the same staging batch the textures already use.
qboolean vk_stage_buffer_copy( VkBuffer dst, const byte *data, int size )
{
	VkBufferCopy region;

	if ( !vk.useUploadQueue || vk.frame_count > 0 ) {
		return qfalse;
	}

	if ( vk_wait_staging_buffer() ) {
		// wait for vkQueueSubmit() completion before a new upload
	}

	vk.staging_buffer.offset = PAD( vk.staging_buffer.offset, 16 );

	if ( vk.staging_buffer.size - vk.staging_buffer.offset < (VkDeviceSize)size ) {
		// try to flush the staging buffer and reset the offset
		vk_flush_staging_buffer( qfalse );
	}

	if ( vk.staging_buffer.size < (VkDeviceSize)size ) {
		// if still not enough - reallocate
		vk_alloc_staging_buffer( size );
	}

	Com_Memcpy( vk.staging_buffer.ptr + vk.staging_buffer.offset, data, size );

	if ( vk.staging_buffer.offset == 0 ) {
		VkCommandBufferBeginInfo begin_info;
		begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		begin_info.pNext = nullptr;
		begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		begin_info.pInheritanceInfo = nullptr;
		VK_CHECK( vkBeginCommandBuffer( vk.staging_command_buffer, &begin_info ) );
	}

	region.srcOffset = vk.staging_buffer.offset;
	region.dstOffset = 0;
	region.size = size;
	vkCmdCopyBuffer( vk.staging_command_buffer, vk.staging_buffer.handle, dst, 1, &region );

	vk.staging_buffer.offset += size;

	return qtrue;
}

void vk_alloc_staging_buffer( VkDeviceSize size )
{
	VkBufferCreateInfo buffer_desc;
	void *data;

	vk_clean_staging_buffer();

	vk.staging_buffer.size = MAX( size, (VkDeviceSize)STAGING_BUFFER_SIZE );
	vk.staging_buffer.size = PAD( vk.staging_buffer.size, 1024 * 1024 );

	buffer_desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	buffer_desc.pNext = nullptr;
	buffer_desc.flags = 0;
	buffer_desc.size = vk.staging_buffer.size;
	buffer_desc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	buffer_desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	buffer_desc.queueFamilyIndexCount = 0;
	buffer_desc.pQueueFamilyIndices = nullptr;
	if ( !vk_create_buffer_memory( &buffer_desc, VK_BUFFER_MEMORY_HOST_WRITE, &vk.staging_buffer.handle,
			&vk.staging_buffer.allocation, &data, "staging buffer" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate a %i KiB staging buffer", (int)( size / 1024 ) );
		return;
	}

	vk.staging_buffer.ptr = (byte*)data;
	vk.staging_buffer.offset = 0;
}

byte *vk_resample_image_data( const int target_format, byte *data, const int data_size, int *bytes_per_pixel )
{
	byte		*buffer;
	uint16_t	*p;
	int			i;

	switch ( target_format ) {
	case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
		buffer = R_ImageScratchAlloc( &s_imageScratch.convert, data_size / 2 );
		p = (uint16_t*)buffer;
		for (i = 0; i < data_size; i += 4, p++) {
			byte r = data[i + 0];
			byte g = data[i + 1];
			byte b = data[i + 2];
			byte a = data[i + 3];
			*p = (uint32_t)((a / 255.0) * 15.0 + 0.5) |
				((uint32_t)((r / 255.0) * 15.0 + 0.5) << 4) |
				((uint32_t)((g / 255.0) * 15.0 + 0.5) << 8) |
				((uint32_t)((b / 255.0) * 15.0 + 0.5) << 12);
		}
		*bytes_per_pixel = 2;
		return buffer; // must be freed after upload!

	case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
		buffer = R_ImageScratchAlloc( &s_imageScratch.convert, data_size / 2 );
		p = (uint16_t*)buffer;
		for (i = 0; i < data_size; i += 4, p++) {
			byte r = data[i + 0];
			byte g = data[i + 1];
			byte b = data[i + 2];
			*p = (uint32_t)((b / 255.0) * 31.0 + 0.5) |
				((uint32_t)((g / 255.0) * 31.0 + 0.5) << 5) |
				((uint32_t)((r / 255.0) * 31.0 + 0.5) << 10) |
				(1 << 15);
		}
		*bytes_per_pixel = 2;
		return buffer; // must be freed after upload!

	case VK_FORMAT_R16G16B16A16_SFLOAT:
		*bytes_per_pixel = 8;
		return data; 

	default:
		*bytes_per_pixel = 4;
		return data;
	}
}

//static int batch_by_format = 0;

// Set by vk_create_image when it REPLACED an image rather than made a new one,
// read and cleared by the upload that follows. See the note at the end of
// vk_upload_image_data.
static qboolean vk_image_replaced = qfalse;

// Set for the duration of R_ReloadImages and nothing else. See its note, and
// the use of it in vk_upload_image_data.
static qboolean vk_bulk_reload = qfalse;

void vk_upload_image_data( image_t *image, int x, int y, int width, 
	int height, int mipmaps, byte *pixels, int size, qboolean update, int layer ) 
{
	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	vk_staging_note( image->imgName, size );

	VkCommandBuffer command_buffer;
	VkBufferImageCopy regions[16];
	VkBufferImageCopy region;

	byte *buf;
	int n = 0, mip_level_size;
	qboolean compressed = qfalse;

	int num_regions = 0;
	int buffer_size = 0;

	// One for every image this renderer had before the light grid; the grid is
	// the only three-dimensional one, it has no mip levels, and the loop below
	// therefore runs once for it.
	const int depth = ( image->depth > 1 ) ? (int)image->depth : 1;

	if ( vk_format_is_block( image->internalFormat ) ) {
		compressed = qtrue;
		buf = pixels;
	}
	else {
		buf = vk_resample_image_data( image->internalFormat, pixels, size, &n /*bpp*/ );
	}

	//if ( batch_by_format != image->internalFormat )
	//{
	//	vk_flush_staging_command_buffer();
	//	batch_by_format = image->internalFormat;
	//}

	while (qtrue) {
		Com_Memset(&region, 0, sizeof(region));
		region.bufferOffset = buffer_size;
		region.bufferRowLength = 0;
		region.bufferImageHeight = 0;
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.mipLevel = num_regions;
		region.imageSubresource.baseArrayLayer = layer;
		region.imageSubresource.layerCount = 1;
		region.imageOffset.x = x;
		region.imageOffset.y = y;
		region.imageOffset.z = 0;
		region.imageExtent.width = width;
		region.imageExtent.height = height;
		region.imageExtent.depth = depth;

		regions[num_regions] = region;
		num_regions++;

		if ( compressed ) {
			size_t sliceBytes = df3::ktx2::ComputeSliceBytes(
				(uint32_t)image->internalFormat, (uint32_t)width, (uint32_t)height );
			if ( sliceBytes == 0 ) {
				// Fallback for legacy 16-byte block formats (e.g. BC3).
				sliceBytes = (size_t)( ( width + 3 ) / 4 ) * (size_t)( ( height + 3 ) / 4 ) * 16u;
			}
			mip_level_size = (int)sliceBytes;
		}
		else {
			mip_level_size = width * height * depth * n;
		}

		buffer_size += mip_level_size;

		if ( num_regions >= mipmaps || (width == 1 && height == 1) || num_regions >= (int)ARRAY_LEN( regions ) )
			break;

		x >>= 1;
		y >>= 1;

		width >>= 1;
		if (width < 1) width = 1;

		height >>= 1;
		if (height < 1) height = 1;
	}

	if ( vk.useUploadQueue )
	{
		if ( vk_wait_staging_buffer() ) {
			// wait for vkQueueSubmit() completion before new upload
		}

		// Align staging offset to 16 bytes for every image upload so
		// VkBufferImageCopy::bufferOffset satisfies texel-block alignment
		// for 8-byte FP16 (VUID-vkCmdCopyBufferToImage-dstImage-07975) and
		// 16-byte block-compressed formats alike.
		vk.staging_buffer.offset = PAD( vk.staging_buffer.offset, 16 );

		if ( vk.staging_buffer.size - vk.staging_buffer.offset < (VkDeviceSize)buffer_size ) {
			// try to flush staging buffer and reset offset
			vk_flush_staging_buffer( qfalse );
		}

		if ( vk.staging_buffer.size /* - vk_world.staging_buffer_offset */ < (VkDeviceSize)buffer_size ) {
			// if still not enough - reallocate staging buffer
			vk_alloc_staging_buffer( buffer_size );
		}

		for ( n = 0; n < num_regions; n++ ) {
			regions[n].bufferOffset += vk.staging_buffer.offset;
		}

		Com_Memcpy( vk.staging_buffer.ptr + vk.staging_buffer.offset, buf, buffer_size );

		if ( vk.staging_buffer.offset == 0 ) {
			VkCommandBufferBeginInfo begin_info;
			begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
			begin_info.pNext = nullptr;
			begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
			begin_info.pInheritanceInfo = nullptr;
			VK_CHECK( vkBeginCommandBuffer( vk.staging_command_buffer, &begin_info ) );
		}

		//CL_RefPrintf( PRINT_WARNING, "batch @%6i + %i %s \n", (int)vk.staging_buffer.offset, (int)buffer_size, image->imgName );
		vk.staging_buffer.offset += buffer_size;

		command_buffer = vk.staging_command_buffer;

		if ( update ) {
			vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );
		} else {
			vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
				VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_HOST_BIT, 0 );
		}

		vkCmdCopyBufferToImage( command_buffer, vk.staging_buffer.handle, image->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, num_regions, regions );

		// final transition after upload comleted
		vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
	}
	else
	{
		// One upload, one command buffer, submitted and waited on right here. The
		// names below are the current ones: this branch used to say
		// vk_world.staging_buffer_size / vk_world.staging_buffer_ptr and to call
		// begin_command_buffer / record_image_layout_transition / end_command_buffer,
		// none of which have existed for a long time, because nothing built it.
		if ( vk.staging_buffer.size < (VkDeviceSize)buffer_size ) {
			vk_alloc_staging_buffer( buffer_size );
		}

		Com_Memcpy( vk.staging_buffer.ptr, buf, buffer_size );

		command_buffer = vk_begin_command_buffer();
		if ( update ) {
			vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );
		} else {
			vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_HOST_BIT, 0 );
		}
		vkCmdCopyBufferToImage( command_buffer, vk.staging_buffer.handle, image->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, num_regions, regions );
		vk_record_image_layout_transition( command_buffer, image->handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
		vk_end_command_buffer( command_buffer, __func__ );
	}

	// The frame that is being recorded right now may already sample this image.
	if ( vk_image_replaced ) {
		vk_image_replaced = qfalse;

		// Not during a bulk reload. The stall above is there because a frame
		// may already be sampling the image being replaced; R_ReloadImages runs
		// from RE_BeginFrame, before any frame is recording, and holds the
		// device idle for the whole pass. Paying a fence wait per image there
		// turns a settings change into minutes.
		if ( vk.frame_count > 0 && !vk_bulk_reload ) {
			vk_flush_staging_buffer( qfalse );
		}
	}

	// this is not ok?
	if ( buf != pixels ) {
		//R_Hunk_FreeTempMemory( buf );
	}
}


void vk_update_descriptor_set( image_t *image, qboolean mipmap ) {
	Vk_Sampler_Def sampler_def;
	VkDescriptorImageInfo image_info;
	VkWriteDescriptorSet descriptor_write;

	Com_Memset(&sampler_def, 0, sizeof(sampler_def));

	sampler_def.address_mode = image->wrapClampMode;

	df3::vk_sampler::ImageFilterClass cls{};
	const char *imgNameStr = image->imgName ? image->imgName : "";
	cls.hasMipmaps = ( mipmap != qfalse );
	// FIX-08: Keep sky domes / rotating nebulae and soft VFX sprite cards smoothly filtered
	// even under boomer-shooter NEAREST world albedo so nebulae never step and cards never box.
	const bool isSmoothVfxOrSky = df3::vk_sampler::IsSmoothVfxOrSkyTextureName( imgNameStr );
	cls.isNormalMap = ( image->type == PHYS_NORMAL || image->type == PHYS_NORMALHEIGHT ||
		( image->flags & IMGFLAG_SMOOTH_FILTER ) != 0 || isSmoothVfxOrSky );
	cls.isLightmap = ( ( image->flags & IMGFLAG_LIGHTMAP ) != 0 );
	cls.isCubemap = ( ( image->flags & IMGFLAG_CUBEMAP ) != 0 );
	cls.is3DVolume = ( image->depth > 1 );
	cls.isUiOrService = df3::vk_sampler::IsUiOrServiceTextureName( imgNameStr );
	cls.retroEffects = ( R_GetActiveRetroEffectsTier() > 0 );

	const df3::vk_sampler::ResolvedGlFilter resolved = df3::vk_sampler::ResolveImageGlFilter(
		cls,
		GlConstToSamplerFilter( gl_filter_max, "gl_filter_max" ),
		GlConstToSamplerFilter( gl_filter_min, "gl_filter_min" ) );

	sampler_def.gl_mag_filter = SamplerFilterToGlConst( resolved.magFilter );
	sampler_def.gl_min_filter = SamplerFilterToGlConst( resolved.minFilter );
	sampler_def.noAnisotropy = resolved.noAnisotropy ? qtrue : qfalse;

	image_info.sampler = vk_find_sampler(&sampler_def);
	image_info.imageView = image->view;
	image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	descriptor_write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	descriptor_write.dstSet = image->descriptor_set;
	descriptor_write.dstBinding = 0;
	descriptor_write.dstArrayElement = 0;
	descriptor_write.descriptorCount = 1;
	descriptor_write.pNext = nullptr;
	descriptor_write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	descriptor_write.pImageInfo = &image_info;
	descriptor_write.pBufferInfo = nullptr;
	descriptor_write.pTexelBufferView = nullptr;

	vkUpdateDescriptorSets(vk.device, 1, &descriptor_write, 0, nullptr);

	// Kept alongside the set, for the callers that push the descriptor into a
	// command buffer instead of binding a set: they need these three fields and
	// this is the only place that knows which sampler this image ended up with.
	image->descriptor_info = image_info;
}

static void vk_destroy_image_resources( VkImage *image, VkImageView *imageView, VmaAllocation *allocation );

// vk_retire_image
static void vk_destroy_retired_entry( vk_retired_image_t *entry )
{
	vk_destroy_image_resources( &entry->image, &entry->view, &entry->allocation );
	if ( entry->descriptor_set != VK_NULL_HANDLE ) {
		vk_free_image_descriptor_set( entry->descriptor_pool, &entry->descriptor_set );
		entry->descriptor_pool = VK_NULL_HANDLE;
	}
}

static void vk_retire_image( image_t *image )
{
	const uint32_t capacity = (uint32_t)ARRAY_LEN( vk.retired_images );

	// Try a non-blocking poll first before treating the queue as full.
	if ( vk.retired_image_count >= capacity ) {
		vk_release_retired_images();
	}

	if ( vk.timeline == VK_NULL_HANDLE || vk.retired_image_count >= capacity ) {
		static qboolean reported = qfalse;

		if ( vk.timeline != VK_NULL_HANDLE && !reported ) {
			reported = qtrue;
			CL_RefPrintf( PRINT_DEVELOPER, "vk_retire_image: more than %u images "
				"retired concurrently, waiting for the device instead\n", capacity );
		}

		vk_wait_idle();
		vk_release_retired_images_all();
		{
			vk_retired_image_t immediate = {
				image->handle, image->view, image->allocation, image->descriptor_set, 0, image->descriptor_pool
			};
			vk_destroy_retired_entry( &immediate );
		}
		image->handle = VK_NULL_HANDLE;
		image->view = VK_NULL_HANDLE;
		image->allocation = VK_NULL_HANDLE;
		image->descriptor_set = VK_NULL_HANDLE;
		image->descriptor_pool = VK_NULL_HANDLE;
		return;
	}

	// Between frames (frame_count == 0), flush any pending staging batch first
	// so any copy into the old image gets a real timeline value before we read
	// max(frameValue, uploadValue).
	if ( vk.frame_count == 0 && vk.staging_buffer.offset > 0 && !vk_bulk_reload ) {
		vk_flush_staging_buffer( qtrue );
	}

	const uint64_t target = vk_retire_target_value( vk.frame_count > 0, vk.frameValue, vk.uploadValue );
	if ( target == 0 ) {
		// Nothing has ever been submitted on this device yet: safe to free now.
		vk_retired_image_t immediate = {
			image->handle, image->view, image->allocation, image->descriptor_set, 0, image->descriptor_pool
		};
		vk_destroy_retired_entry( &immediate );
		image->handle = VK_NULL_HANDLE;
		image->view = VK_NULL_HANDLE;
		image->allocation = VK_NULL_HANDLE;
		image->descriptor_set = VK_NULL_HANDLE;
		image->descriptor_pool = VK_NULL_HANDLE;
		return;
	}

	vk_debug( "retiring image %s until timeline reaches %llu\n",
		image->imgName, (unsigned long long)target );

	vk_retired_image_t *slot = &vk.retired_images[vk.retired_image_count++];
	slot->image = image->handle;
	slot->view = image->view;
	slot->allocation = image->allocation;
	slot->descriptor_set = image->descriptor_set;
	slot->timeline_value = target;
	slot->descriptor_pool = image->descriptor_pool;

	image->handle = VK_NULL_HANDLE;
	image->view = VK_NULL_HANDLE;
	image->allocation = VK_NULL_HANDLE;
	image->descriptor_set = VK_NULL_HANDLE;
	image->descriptor_pool = VK_NULL_HANDLE;
}

void vk_stamp_retired_images( uint64_t value )
{
	vk_retire_stamp_pending( vk.retired_images, vk.retired_image_count, value );
}

/*
================
vk_release_retired_images

Releases retired images and their descriptor sets whose timeline value has
already been reached by the GPU (FND-70 + FIX-23).
================
*/
void vk_release_retired_images( void )
{
	vk_retired_image_t ready[VK_MAX_RETIRED_IMAGES * NUM_COMMAND_BUFFERS];
	uint32_t ready_count = 0;
	uint64_t completed = 0;
	uint32_t i;

	if ( vk.retired_image_count == 0 || vk.device == VK_NULL_HANDLE || vk.timeline == VK_NULL_HANDLE ) {
		return;
	}

	VK_CHECK( vkGetSemaphoreCounterValue( vk.device, vk.timeline, &completed ) );

	vk_retire_partition_ready( vk.retired_images, &vk.retired_image_count,
		completed, ready, &ready_count );

	for ( i = 0; i < ready_count; i++ ) {
		vk_destroy_retired_entry( &ready[i] );
	}
}

/*
================
vk_release_retired_images_all

Unconditionally destroys every retired image and frees its descriptor set.
Callers must have already called vk_wait_idle() (device idle).
================
*/
void vk_release_retired_images_all( void )
{
	uint32_t i;

	for ( i = 0; i < vk.retired_image_count; i++ ) {
		vk_destroy_retired_entry( &vk.retired_images[i] );
	}

	vk.retired_image_count = 0;
}

void vk_create_image( image_t *image, int width, int height, int mip_levels ) {
	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	VkFormat			format = (VkFormat)image->internalFormat;
	VkImageCreateFlags	image_flags = 0;
	VkImageViewType		view_type = (VkImageViewType)VK_IMAGE_VIEW_TYPE_2D;
	const VkDescriptorSet old_descriptor_set = image->descriptor_set;

	// The old image, view, allocation, and descriptor set go on the timeline-
	// gated retirement list rather than being destroyed or overwritten in place
	// while an earlier submitted frame may still reference them (FND-70, FIX-23).
	if ( image->handle || image->view || image->descriptor_set ) {
		vk_retire_image( image );
		vk_image_replaced = qtrue;
	}

	if ( image->flags & IMGFLAG_CUBEMAP ) {
		image_flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
		view_type = VK_IMAGE_VIEW_TYPE_CUBE;
	}

	if ( image->depth > 1 ) {
		view_type = VK_IMAGE_VIEW_TYPE_3D;
	}

	// create image
	{
		// TRANSFER_SRC is not speculative: vk_render_splash blits the splash
		// image into the swapchain, and that image is an ordinary image_t. The
		// flag costs nothing on an optimally tiled image and it is what the
		// transition to TRANSFER_SRC_OPTIMAL requires.
		VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
			| VK_IMAGE_USAGE_SAMPLED_BIT;

		if ( image->flags & IMGFLAG_STORAGE )
			usage |= VK_IMAGE_USAGE_STORAGE_BIT;

		VkImageCreateInfo desc;
		desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		desc.pNext = nullptr;
		desc.flags = image_flags;
		desc.imageType = ( image->depth > 1 ) ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
		desc.format = format;
		desc.extent.width = width;
		desc.extent.height = height;
		desc.extent.depth = ( image->depth > 1 ) ? image->depth : 1;
		desc.mipLevels = mip_levels;
		desc.arrayLayers = image->layers;
		desc.samples = VK_SAMPLE_COUNT_1_BIT;
		desc.tiling = VK_IMAGE_TILING_OPTIMAL;
		desc.usage = usage;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		desc.queueFamilyIndexCount = 0;
		desc.pQueueFamilyIndices = nullptr;
		desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		if ( !vk_create_image_memory( &desc, &image->handle, &image->allocation, image->imgName ) ) {
			Com_Error( ERR_DROP, "Vulkan: out of device memory creating image '%s' (%ix%i)",
				image->imgName, width, height );
			return;
		}
	}

	// create image view
	{
		VkImageViewCreateInfo desc;
		desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		desc.pNext = nullptr;
		desc.flags = 0;
		desc.image = image->handle;
		desc.viewType = (VkImageViewType)view_type;
		desc.format = format;
		desc.components = textureMapTypes[image->type].swizzle;
		desc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		desc.subresourceRange.baseMipLevel = 0;
		desc.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
		desc.subresourceRange.baseArrayLayer = 0;
		desc.subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;
		VK_CHECK( vkCreateImageView( vk.device, &desc, nullptr, &image->view ) );
	}

	if ( !vk.active ) // splash screen does not require a descriptorset
		return;

	// create associated descriptor set from the growable image pool chain (FND-77)
	if ( image->descriptor_set == VK_NULL_HANDLE )
	{
		vk_alloc_image_descriptor_set( &image->descriptor_set, &image->descriptor_pool );
	}

	vk_update_descriptor_set( image, mip_levels > 1 ? qtrue : qfalse );

	// If any currently bound TMU slot on the active command buffer still
	// caches the retired descriptor set, point it at the fresh one.
	if ( old_descriptor_set != VK_NULL_HANDLE && vk.cmd != nullptr ) {
		for ( uint32_t tmu = 0; tmu < ARRAY_LEN( vk.cmd->descriptor_set.current ); tmu++ ) {
			if ( vk.cmd->descriptor_set.current[tmu] == old_descriptor_set ) {
				vk_update_descriptor( (int)tmu, image->descriptor_set );
			}
		}
	}

	VK_SET_OBJECT_NAME( image->handle, image->imgName, VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
	VK_SET_OBJECT_NAME( image->view, image->imgName, VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
	VK_SET_OBJECT_NAME( image->descriptor_set, image->imgName, VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_EXT );
}

static void vk_destroy_image_resources( VkImage *image, VkImageView *imageView, VmaAllocation *allocation )
{
	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}
	if ( image != nullptr ) {
		vk_destroy_image_memory( image, allocation );
	}
	if ( imageView != nullptr ) {
		if ( *imageView != VK_NULL_HANDLE ) {
			vkDestroyImageView( vk.device, *imageView, nullptr );
			*imageView = VK_NULL_HANDLE;
		}
	}
}

// WHAT SURVIVES A MAP CHANGE - LOAD-07.
int			tr_imagesKept;
int			tr_imagesDropped;
int			tr_imagesEvicted;

// Which map load an image was last asked for. A map change that keeps its
// pictures has to have an answer to "which ones", or a session that walks
// through a campaign accumulates every texture of every map it has seen - and
// with a high-resolution override pack that is the whole of video memory. An
// image the map that just ended never touched is the first thing to go.
int			tr_mapLoadCount;

void R_ImageTouched( image_t *image )
{
	if ( image != nullptr ) {
		image->lastMapUsed = tr_mapLoadCount;
	}
}

/*
ROUGHLY HOW MUCH VIDEO MEMORY ONE PICTURE IS.

The same arithmetic the imagelist command has always printed, moved here because
it stopped being a diagnostic: the budget below decides what to keep with it. An
estimate is the honest word - the driver's own padding is not visible from here -
but it is the same estimate for every image, so the comparison it is used for is
sound even where the absolute number is not.
*/
int R_ImageEstimatedBytes( const image_t *image )
{
	int	bytes;

	if ( image == nullptr ) {
		return 0;
	}

	bytes = (int)image->uploadHeight * (int)image->uploadWidth;

	if ( vk_format_is_block( image->internalFormat ) ) {
		// BC4 is 4 bits/texel (8 B per 4x4 block); BC3/BC5/BC6H/BC7 are 8 bits/texel (16 B per 4x4 block).
		if ( image->internalFormat == (int)VK_FORMAT_BC4_UNORM_BLOCK ||
		     image->internalFormat == (int)VK_FORMAT_BC4_SNORM_BLOCK ) {
			bytes = ( bytes + 1 ) / 2;
		}
		if ( image->mipLevels > 1 ) {
			bytes += bytes / 3;
		}
		if ( image->layers > 1 ) {
			bytes *= (int)image->layers;
		}
		return bytes;
	}

	switch ( image->internalFormat )
	{
	case VK_FORMAT_B8G8R8A8_UNORM:
	case VK_FORMAT_R8G8B8A8_UNORM:
	case VK_FORMAT_R8G8B8A8_SRGB:
	case VK_FORMAT_B8G8R8A8_SRGB:
		bytes *= 4;
		break;
	case VK_FORMAT_R8G8B8_UNORM:
		bytes *= 3;
		break;
	case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
	case VK_FORMAT_A1R5G5B5_UNORM_PACK16:
		bytes *= 2;
		break;
	default:
		bytes *= 4;				// the safe way to be wrong about a new format
		break;
	}

	// mipmap adds about 50%
	if ( image->flags & IMGFLAG_MIPMAP ) {
		bytes += bytes / 2;
	}

	if ( image->layers > 1 ) {
		bytes *= (int)image->layers;
	}

	return bytes;
}

// Whether the last teardown kept anything. R_Init reads it to decide whether to
// carry tr.images across its memset and whether to leave the hash table alone;
// vk_delete_textures clears it, because after that there is nothing to carry.
qboolean	tr_imagesCarried;

qboolean R_ImageIsGenerated( const image_t *image )
{
	// The renderer's own convention for "there is no file behind this".
	return ( image->imgName == nullptr || image->imgName[0] == '*' ||
		image->imgName[0] == '_' ) ? qtrue : qfalse;
}

void R_DropGeneratedImages( void )
{
	int	i;

	tr_imagesKept = 0;
	tr_imagesDropped = 0;
	tr_imagesEvicted = 0;

#ifdef VK_CUBEMAP
	Com_Memset( &tr.skyIblCubemap, 0, sizeof( tr.skyIblCubemap ) );
#endif

	vk_wait_idle();

	for ( i = 0; i < (int)tr.images.count; i++ ) {
		image_t	*img = tr.images.items[i];

		if ( img == nullptr ) {
			continue;		// a hole from an earlier map
		}

		if ( !R_ImageIsGenerated( img ) ) {
			// Kept. The descriptor set is about to be invalidated with the
			// whole pool, so it is forgotten rather than left dangling.
			img->descriptor_set = VK_NULL_HANDLE;
			img->descriptor_pool = VK_NULL_HANDLE;
			tr_imagesKept++;
			continue;
		}

		vk_destroy_image_resources( &img->handle, &img->view, &img->allocation );
		R_ImageUnhash( img );
		R_Z_Free( img );
		tr.images.items[i] = nullptr;
		tr_imagesDropped++;
	}

	Com_Memset( tr.scratchImage, 0, sizeof( tr.scratchImage ) );
	Com_Memset( glState.currenttextures, 0, sizeof( glState.currenttextures ) );

	// AND A CEILING, because without one this is a leak with a good reason.
	{
		const int	budget = r_keepImagesMB->integer * 1024 * 1024;
		int			bytes = 0;
		int			pass;

		for ( i = 0; i < (int)tr.images.count; i++ ) {
			bytes += R_ImageEstimatedBytes( tr.images.items[i] );
		}

		// Pass one drops what the last map did not use; pass two drops anything.
		for ( pass = 0; pass < 2 && bytes > budget && budget > 0; pass++ ) {
			for ( i = 0; i < (int)tr.images.count && bytes > budget; i++ ) {
				image_t	*img = tr.images.items[i];

				if ( img == nullptr ) {
					continue;
				}

				if ( pass == 0 && img->lastMapUsed >= tr_mapLoadCount ) {
					continue;	// used by the map that just ended
				}

				bytes -= R_ImageEstimatedBytes( img );
				vk_destroy_image_resources( &img->handle, &img->view, &img->allocation );
				R_ImageUnhash( img );
				R_Z_Free( img );
				tr.images.items[i] = nullptr;
				tr_imagesKept--;
				tr_imagesEvicted++;
			}
		}

		tr_mapLoadCount++;

		CL_RefPrintf( PRINT_ALL, "images: %i kept across the map change (%i.%01i MB), "
			"%i generated one(s) dropped, %i let go of for the budget\n",
			tr_imagesKept, bytes / 1048576, ( ( bytes % 1048576 ) * 10 ) / 1048576,
			tr_imagesDropped, tr_imagesEvicted );
	}

	tr_imagesCarried = ( tr_imagesKept > 0 ) ? qtrue : qfalse;
}

/*
And the other half: the descriptor pool has been reset, so every kept image needs
a set again. Nothing is uploaded - the VkImage and its view were never destroyed
- so this is the cost of a map change for a picture that survived it, against
reading, decoding, mipping and uploading it.
*/
void R_RestoreKeptImages( void )
{
	int	i, restored = 0;

	if ( !vk.active ) {
		return;
	}

	for ( i = 0; i < (int)tr.images.count; i++ ) {
		image_t	*img = tr.images.items[i];

		if ( img == nullptr || img->handle == VK_NULL_HANDLE ) {
			continue;
		}

		if ( img->descriptor_set != VK_NULL_HANDLE ) {
			continue;
		}

		vk_alloc_image_descriptor_set( &img->descriptor_set, &img->descriptor_pool );

		vk_update_descriptor_set( img, ( img->flags & IMGFLAG_MIPMAP ) ? qtrue : qfalse );
		restored++;
	}

	if ( restored > 0 ) {
		CL_RefPrintf( PRINT_ALL, "images: %i kept picture(s) given a descriptor again\n", restored );
	}
}

void vk_delete_textures( void ) {
	int i;

	assert( R_ImagePipePending() == 0 );
	R_ImagePipeCancel();

	vk_wait_idle();
	vk_release_retired_images_all();

	if ( tr.images.count == 0 ) {
		return;
	}

	for (i = 0; i < (int)tr.images.count; i++) {
		image_t *img = tr.images.items[i];

		// A hole left by a map change that kept its pictures.
		if ( img == nullptr ) {
			continue;
		}

		vk_destroy_image_resources( &img->handle, &img->view, &img->allocation );

		// img->descriptor will be released with pool reset
	}

	R_DestroyImagesPool();

	// Nothing left to carry - see R_DropGeneratedImages for the other half.
	tr_imagesCarried = qfalse;
	tr_imagesKept = 0;

	Com_Memset(tr.scratchImage, 0, sizeof(tr.scratchImage));
	Com_Memset(glState.currenttextures, 0, sizeof(glState.currenttextures));
}

// R_ReloadImages
void R_ReloadImages( void )
{
	int		i;
	int		reloaded = 0, generated = 0, noFile = 0;
	int		start, end;

	if ( tr.images.count == 0 ) {
		return;
	}

	start = Sys_Milliseconds();

	// Before anything is thrown away, and BOTH of these are needed.
	R_ImagePipeDrain();
	vk_flush_staging_buffer( qfalse );
	vk_wait_idle();

	vk_bulk_reload = qtrue;

	for ( i = 0; i < (int)tr.images.count; i++ ) {
		image_t	*image = tr.images.items[i];
		byte	*pic;
		int		width, height;

		if ( image == nullptr || image->imgName == nullptr ) {
			continue;
		}

		// The renderer's own convention for "there is no file behind this".
		if ( image->imgName[0] == '*' || image->imgName[0] == '_' ) {
			generated++;
			continue;
		}

		// A cubemap is assembled rather than loaded, and vk_upload_cube takes
		// no pixels at all.
		if ( image->flags & IMGFLAG_CUBEMAP ) {
			generated++;
			continue;
		}

		df3::ktx2::Image ktx;
		if ( R_LoadKtx2ByName( image->imgName, ktx ) && vk_ktx2_format_supported( ktx.vkFormat ) ) {
			image->width = (int)ktx.width;
			image->height = (int)ktx.height;
			vk_upload_ktx2_image( image, ktx );
			reloaded++;
			vk_release_retired_images_all();
			continue;
		}

		R_LoadImage( image->imgName, &pic, &width, &height );

		if ( pic == nullptr ) {
			noFile++;
			continue;
		}

		// From the file, not from the image: the dimensions on the image_t are
		// what the LAST upload produced, and if picmip has changed since then
		// they are already shifted. Uploading from those would shift them
		// again, and again on every change, which is a texture that halves
		// every time the player touches a slider.
		image->width = width;
		image->height = height;

		vk_upload_image( image, pic );

		R_ImageFreePixels( pic );
		reloaded++;

		// Drained every time rather than left to fill. The device is already
		// idle here, so releasing immediately is safe.
		vk_release_retired_images_all();
	}

	vk_bulk_reload = qfalse;

	// One flush for the whole pass instead of one per image.
	if ( vk.frame_count > 0 ) {
		vk_flush_staging_buffer( qfalse );
	}

	vk_wait_idle();

	end = Sys_Milliseconds();

	CL_RefPrintf( PRINT_ALL, "reloaded %i image(s) in %i ms; %i generated and "
		"%i with no file to reload from were left alone\n",
		reloaded, end - start, generated, noFile );
}

image_t *R_GetLoadedImage( const char *name, int flags ) {
	long	hash;
	image_t	*image;

	hash = generateHashValue(name);
	for ( image = hashTable[hash]; image; image = image->next ) {
		if ( !strcmp( name, image->imgName ) ) {
			// the white image can be used with any set of parms, but other mismatches are errors
			if ( strcmp( name, "*white" ) ) {
				if ( image->flags != flags ) {
					CL_RefPrintf( PRINT_DEVELOPER, "WARNING: reused image %s with mixed flags (%i vs %i)\n", name, image->flags, flags );
				}
			}
			R_ImageTouched( image );
			return image;
		}
	}

	return nullptr;
}

// TWO HALVES, BECAUSE THREE THINGS WANT SOMETHING BETWEEN THEM - LOAD-01.
image_t *R_AllocImage( const char *name, int width, int height, imgFlags_t flags, int format, uint32_t type ) {
    image_t				*image;
    int					namelen;
    long				hash;

    namelen = (int)strlen(name) + 1;
    if (namelen > MAX_QPATH) {
        Com_Error(ERR_DROP, "R_CreateImage: \"%s\" is too long", name);
    }

    //image = (image_t*)R_Z_Malloc(sizeof(*image) + namelen + namelen2, TAG_IMAGE_T, qtrue);
    //image = (image_t*)R_Hunk_Alloc(sizeof(*image) + namelen, h_low);
	image = (image_t*)R_Z_Malloc(sizeof(*image) + namelen, TAG_IMAGE_T);
	Com_Memset(image, 0, sizeof(*image) + namelen);

    image->imgName = (char*)(image + 1);
    memcpy(image->imgName, name, (size_t)namelen);

    hash = generateHashValue(name);
    image->next = hashTable[hash];
    hashTable[hash] = image;

    R_AddImageToPool(image);

    image->flags = flags;
    image->width = width;
    image->height = height;
    image->type = vk_find_texture_type( type );

    if (namelen > 6 && Q_stristr(image->imgName, "maps/") == image->imgName && Q_stristr(image->imgName + 6, "/lm_") != nullptr) {
        // external lightmap atlases stored in maps/<mapname>/lm_XXXX textures
        //image->flags = IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE | IMGFLAG_COLORSHIFT;
		image->flags |= IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE;
    }

    if (flags & IMGFLAG_CLAMPTOBORDER)
        image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    else if (flags & IMGFLAG_CLAMPTOEDGE)
        image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    else
        image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_REPEAT;

    image->handle = VK_NULL_HANDLE;
	image->view = VK_NULL_HANDLE;
	image->descriptor_set = VK_NULL_HANDLE;
	image->descriptor_pool = VK_NULL_HANDLE;
	image->internalFormat = format;

    return image;
}

// The second half. Safe to call more than once on the same image: that is what
// R_ReloadImages does, and vk_create_image retires the old VkImage rather than
// leaking it.
void R_FillImage( image_t *image, byte *pic ) {

	if ( image->flags & IMGFLAG_CUBEMAP )
		vk_upload_cube( image );
	else
		vk_upload_image( image, pic );
}

image_t *R_CreateImage( const char *name, byte *pic, int width, int height, imgFlags_t flags, int format, uint32_t type ) {
	image_t	*image = R_AllocImage( name, width, height, flags, format, type );

	R_FillImage( image, pic );


    return image;
}

static df3::vram::VramStreamingStats s_vramStats;

// AST-35 + AST-39: Direct GPU upload of a pre-compressed/mipmapped 2D KTX2
// texture starting at forcedFirstMip (<0 selects baseMip from r_picmip and
// maxTextureSize, respecting VRAM pressure when r_mipStreaming is active).
static void vk_upload_ktx2_image_ex( image_t *image, const df3::ktx2::Image &ktx, int forcedFirstMip )
{
	if ( !image || ktx.levels.empty() ) {
		return;
	}

	size_t baseMip = 0;
	if ( ( image->flags & IMGFLAG_PICMIP ) && r_picmip->integer > 0 && ktx.levels.size() > 1 ) {
		baseMip = std::min<size_t>( (size_t)r_picmip->integer, ktx.levels.size() - 1 );
	}
	while ( baseMip + 1 < ktx.levels.size() &&
	        ( (int)ktx.levels[baseMip].width > glConfig.maxTextureSize ||
	          (int)ktx.levels[baseMip].height > glConfig.maxTextureSize ) ) {
		baseMip++;
	}

	const bool wantMipmap = ( image->flags & IMGFLAG_MIPMAP ) != 0;
	const bool streamable = wantMipmap
		&& ktx.levels.size() > 1
		&& ktx.faceCount == 1
		&& ktx.depth <= 1
		&& !image->isLightmap
		&& !R_ImageIsGenerated( image )
		&& ( ( image->flags & IMGFLAG_CUBEMAP ) == 0 );

	size_t firstMip = baseMip;
	if ( forcedFirstMip >= 0 ) {
		firstMip = std::clamp<size_t>( (size_t)forcedFirstMip, baseMip, ktx.levels.size() - 1 );
	} else if ( streamable && r_mipStreaming && r_mipStreaming->integer && vk.allocator != VK_NULL_HANDLE ) {
		// Load-time OOM guard: if VMA usage is already over effective budget,
		// start this KTX2 texture at its demoted floor mip and promote on demand.
		VkDeviceSize vmaUsage = 0, vmaBudget = 0, vmaAlloc = 0;
		vk_get_vram_budget( &vmaUsage, &vmaBudget, &vmaAlloc );
		const uint64_t effBudget = df3::vram::ComputeEffectiveBudgetBytes(
			(uint64_t)vmaBudget, r_vramBudgetMB ? r_vramBudgetMB->integer : 0 );
		const uint64_t highMark = ( effBudget * 90ull ) / 100ull;
		if ( (uint64_t)vmaUsage > highMark ) {
			const uint32_t minDim = (uint32_t)Com_Clamp( 16, 1024,
				r_mipStreamMinDim ? r_mipStreamMinDim->integer : 128 );
			firstMip = df3::vram::ComputeMaxEvictMip(
				ktx.width, ktx.height, (uint8_t)baseMip, (uint8_t)ktx.levels.size(), minDim );
		}
	}

	size_t mipCount = wantMipmap ? ( ktx.levels.size() - firstMip ) : 1;
	if ( mipCount > 16 ) {
		mipCount = 16;
	}

	const int uploadW = (int)ktx.levels[firstMip].width;
	const int uploadH = (int)ktx.levels[firstMip].height;

	image->internalFormat = (int)ktx.vkFormat;
	image->uploadWidth = uploadW;
	image->uploadHeight = uploadH;
	image->mipLevels = (int)mipCount;
	image->layers = 1;
	image->ktx2Streamable = streamable ? 1u : 0u;
	image->ktx2TotalMips = (uint8_t)std::min<size_t>( ktx.levels.size(), 255u );
	image->ktx2BaseMip = (uint8_t)std::min<size_t>( baseMip, 255u );
	image->ktx2ResidentMip = (uint8_t)std::min<size_t>( firstMip, 255u );

	size_t totalBytes = 0;
	for ( size_t m = 0; m < mipCount; ++m ) {
		const df3::ktx2::MipLevel &lvl = ktx.levels[firstMip + m];
		totalBytes += lvl.faceBytes;
	}
	image->residentBytes = (uint64_t)totalBytes;

	if ( vk.device == VK_NULL_HANDLE ) {
		tr_upKtx2++;
		tr_upLevels += (int)mipCount;
		return;
	}

	std::vector<byte> payload( totalBytes );
	size_t off = 0;
	for ( size_t m = 0; m < mipCount; ++m ) {
		const df3::ktx2::MipLevel &lvl = ktx.levels[firstMip + m];
		const uint8_t *src = lvl.FaceData( 0, 0, ktx.faceCount );
		if ( src && lvl.faceBytes > 0 ) {
			Com_Memcpy( payload.data() + off, src, lvl.faceBytes );
		}
		off += lvl.faceBytes;
	}

	vk_create_image( image, uploadW, uploadH, (int)mipCount );
	vk_upload_image_data( image, 0, 0, uploadW, uploadH, (int)mipCount,
		payload.data(), (int)payload.size(), qfalse, 0 );

	tr_upKtx2++;
	tr_upLevels += (int)mipCount;
}

void vk_upload_ktx2_image( image_t *image, const df3::ktx2::Image &ktx )
{
	vk_upload_ktx2_image_ex( image, ktx, -1 );
}

// AST-39: Per-frame VMA VRAM budget enforcement and LRU/MRU KTX2 mip streaming.
// Runs in RE_BeginFrame while vk.frame_count == 0 (between command buffers) so
// retired VkImage/VkImageView/VmaAllocation handles stay alive until GPU finish.
void R_VramBudgetTick( void )
{
	if ( vk.device == VK_NULL_HANDLE || vk.allocator == VK_NULL_HANDLE ) {
		return;
	}
	if ( !r_mipStreaming || !r_mipStreaming->integer ) {
		return;
	}
	if ( tr.images.count == 0 ) {
		return;
	}

	VkDeviceSize vmaUsage = 0, vmaBudget = 0, vmaAlloc = 0;
	vk_get_vram_budget( &vmaUsage, &vmaBudget, &vmaAlloc );

	df3::vram::VramBudgetConfig cfg{};
	cfg.effectiveBudgetBytes = df3::vram::ComputeEffectiveBudgetBytes(
		(uint64_t)vmaBudget, r_vramBudgetMB ? r_vramBudgetMB->integer : 0 );
	cfg.minResidentDim = (uint32_t)Com_Clamp( 16, 1024,
		r_mipStreamMinDim ? r_mipStreamMinDim->integer : 128 );

	std::vector<df3::vram::StreamableTextureDesc> descs;
	descs.reserve( 64 );

	uint32_t streamableCount = 0;
	uint32_t demotedCount = 0;
	uint64_t streamableResidentBytes = 0;
	uint64_t streamableFullBytes = 0;

	for ( uint32_t i = 0; i < tr.images.count; ++i ) {
		const image_t *img = tr.images.items[i];
		if ( img == nullptr ) {
			continue;
		}
		if ( !img->ktx2Streamable || img->ktx2TotalMips <= 1 ) {
			continue;
		}
		streamableCount++;
		if ( img->ktx2ResidentMip > img->ktx2BaseMip ) {
			demotedCount++;
		}
		const uint64_t resBytes = img->residentBytes
			? img->residentBytes
			: df3::vram::ComputeMipChainBytes( (uint32_t)img->internalFormat,
				img->width, img->height, img->ktx2ResidentMip, img->ktx2TotalMips );
		const uint64_t fullBytes = df3::vram::ComputeMipChainBytes(
			(uint32_t)img->internalFormat, img->width, img->height, img->ktx2BaseMip, img->ktx2TotalMips );
		streamableResidentBytes += resBytes;
		streamableFullBytes += fullBytes;

		df3::vram::StreamableTextureDesc d{};
		d.id = i;
		d.width = img->width;
		d.height = img->height;
		d.vkFormat = (uint32_t)img->internalFormat;
		d.totalMips = img->ktx2TotalMips;
		d.baseMip = img->ktx2BaseMip;
		d.residentMip = img->ktx2ResidentMip;
		d.lastUsedFrame = img->frameUsed;
		d.pinned = false;
		descs.push_back( d );
	}

	s_vramStats.streamableCount = streamableCount;
	s_vramStats.demotedCount = demotedCount;
	s_vramStats.streamableResidentBytes = streamableResidentBytes;
	s_vramStats.streamableFullBytes = streamableFullBytes;
	s_vramStats.lastTickFrame = tr.frameCount;

	if ( descs.empty() ) {
		return;
	}

	const uint64_t trackedUsage = std::max<uint64_t>( (uint64_t)vmaUsage, (uint64_t)vmaAlloc );
	const std::vector<df3::vram::StreamAction> actions =
		df3::vram::PlanMipStreamingTick( tr.frameCount, trackedUsage, cfg, descs );

	for ( const auto &act : actions ) {
		if ( act.id >= tr.images.count ) {
			continue;
		}
		image_t *img = tr.images.items[act.id];
		if ( img == nullptr || !img->ktx2Streamable || img->imgName == nullptr ) {
			continue;
		}
		df3::ktx2::Image ktx;
		if ( !R_LoadKtx2ByName( img->imgName, ktx ) || !vk_ktx2_format_supported( ktx.vkFormat ) ) {
			// Source vanished or invalid: pin so we don't retry every frame.
			img->ktx2Streamable = 0;
			continue;
		}
		const uint64_t beforeBytes = img->residentBytes;
		vk_upload_ktx2_image_ex( img, ktx, (int)act.targetMip );
		const uint64_t afterBytes = img->residentBytes;

		if ( act.kind == df3::vram::StreamActionKind::Demote ) {
			s_vramStats.evictions++;
			if ( beforeBytes > afterBytes ) {
				s_vramStats.bytesFreed += ( beforeBytes - afterBytes );
			}
			CL_RefPrintf( PRINT_DEVELOPER,
				"AST-39: demoted KTX2 '%s' -> mip %u (%ux%u, saved %u KiB)\n",
				img->imgName, (unsigned)img->ktx2ResidentMip,
				img->uploadWidth, img->uploadHeight,
				(unsigned)( ( beforeBytes > afterBytes ? ( beforeBytes - afterBytes ) : 0 ) / 1024 ) );
		} else {
			s_vramStats.promotions++;
			s_vramStats.bytesUploaded += afterBytes;
			CL_RefPrintf( PRINT_DEVELOPER,
				"AST-39: promoted KTX2 '%s' -> mip %u (%ux%u, %u KiB)\n",
				img->imgName, (unsigned)img->ktx2ResidentMip,
				img->uploadWidth, img->uploadHeight,
				(unsigned)( afterBytes / 1024 ) );
		}
	}
}

void R_VramStats_f( void )
{
	VkDeviceSize vmaUsage = 0, vmaBudget = 0, vmaAlloc = 0;
	vk_get_vram_budget( &vmaUsage, &vmaBudget, &vmaAlloc );

	const uint64_t effBudget = df3::vram::ComputeEffectiveBudgetBytes(
		(uint64_t)vmaBudget, r_vramBudgetMB ? r_vramBudgetMB->integer : 0 );

	uint32_t totalImages = 0;
	uint32_t streamableCount = 0;
	uint32_t demotedCount = 0;
	uint64_t estTotalBytes = 0;
	uint64_t streamResBytes = 0;
	uint64_t streamFullBytes = 0;

	for ( uint32_t i = 0; i < tr.images.count; ++i ) {
		const image_t *img = tr.images.items[i];
		if ( img == nullptr ) {
			continue;
		}
		totalImages++;
		estTotalBytes += (uint64_t)R_ImageEstimatedBytes( img );
		if ( img->ktx2Streamable ) {
			streamableCount++;
			if ( img->ktx2ResidentMip > img->ktx2BaseMip ) {
				demotedCount++;
			}
			streamResBytes += img->residentBytes;
			streamFullBytes += df3::vram::ComputeMipChainBytes(
				(uint32_t)img->internalFormat, img->width, img->height, img->ktx2BaseMip, img->ktx2TotalMips );
		}
	}

	CL_RefPrintf( PRINT_ALL,
		"vramstats: VMA device-local usage=%u MiB (alloc=%u MiB) / heap budget=%u MiB (ext=%s)\n",
		(unsigned)( vmaUsage / ( 1024 * 1024 ) ),
		(unsigned)( vmaAlloc / ( 1024 * 1024 ) ),
		(unsigned)( vmaBudget / ( 1024 * 1024 ) ),
		vk.memoryBudget ? "VK_EXT_memory_budget" : "VMA-est" );
	CL_RefPrintf( PRINT_ALL,
		"  effective budget=%u MiB (r_vramBudgetMB=%i, r_mipStreaming=%i, minDim=%i)\n",
		(unsigned)( effBudget / ( 1024 * 1024 ) ),
		r_vramBudgetMB ? r_vramBudgetMB->integer : 0,
		r_mipStreaming ? r_mipStreaming->integer : 0,
		r_mipStreamMinDim ? r_mipStreamMinDim->integer : 128 );
	CL_RefPrintf( PRINT_ALL,
		"  images=%u (est %u MiB), KTX2 streamable=%u (demoted=%u, resident %u KiB / full %u KiB)\n",
		totalImages, (unsigned)( estTotalBytes / ( 1024 * 1024 ) ),
		streamableCount, demotedCount,
		(unsigned)( streamResBytes / 1024 ), (unsigned)( streamFullBytes / 1024 ) );
	CL_RefPrintf( PRINT_ALL,
		"  streaming totals: %llu demotion(s) (%u KiB freed), %llu promotion(s) (%u KiB uploaded)\n",
		(unsigned long long)s_vramStats.evictions, (unsigned)( s_vramStats.bytesFreed / 1024 ),
		(unsigned long long)s_vramStats.promotions, (unsigned)( s_vramStats.bytesUploaded / 1024 ) );
}

image_t *R_CreateImageFromKtx2( const char *name, const df3::ktx2::Image &ktx, imgFlags_t flags, uint32_t type )
{
	image_t *image = R_AllocImage( name, (int)ktx.width, (int)ktx.height, flags, (int)ktx.vkFormat, type );
	vk_upload_ktx2_image( image, ktx );
	return image;
}

// A volume, which for now means one thing: the map's light grid, so that a
// fragment inside a fog brush can ask what the light is where it stands.
image_t *R_CreateImage3D( const char *name, byte *pic, int width, int height, int depth )
{
	image_t	*image;
	int		namelen;
	long	hash;

	namelen = (int)strlen( name ) + 1;
	if ( namelen > MAX_QPATH ) {
		Com_Error( ERR_DROP, "R_CreateImage3D: \"%s\" is too long", name );
	}

	image = (image_t*)R_Z_Malloc( sizeof( *image ) + namelen, TAG_IMAGE_T );
	Com_Memset( image, 0, sizeof( *image ) + namelen );

	image->imgName = (char*)( image + 1 );
	memcpy( image->imgName, name, (size_t)namelen );

	hash = generateHashValue( name );
	image->next = hashTable[hash];
	hashTable[hash] = image;

	R_AddImageToPool( image );

	image->flags = IMGFLAG_CLAMPTOEDGE | IMGFLAG_NOSCALE | IMGFLAG_NO_COMPRESSION;
	image->width = image->uploadWidth = width;
	image->height = image->uploadHeight = height;
	image->depth = depth;
	image->layers = 1;
	image->mipLevels = 1;
	image->type = vk_find_texture_type( 0 );
	image->wrapClampMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	image->internalFormat = VK_FORMAT_R8G8B8A8_UNORM;

	vk_create_image( image, width, height, 1 );
	vk_upload_image_data( image, 0, 0, width, height, 1, pic,
		width * height * depth * 4, qfalse, 0 );

	return image;
}

void R_UpdateImage3DInPlace( image_t *image, byte *pic, int width, int height, int depth )
{
	if ( !image || !pic || width < 1 || height < 1 || depth < 1 ) {
		return;
	}
	image->width = image->uploadWidth = width;
	image->height = image->uploadHeight = height;
	image->depth = depth;
	image->layers = 1;
	image->mipLevels = 1;
	image->internalFormat = VK_FORMAT_R8G8B8A8_UNORM;

	vk_create_image( image, width, height, 1 );
	vk_upload_image_data( image, 0, 0, width, height, 1, pic,
		width * height * depth * 4, qfalse, 0 );
}

qboolean RE_ReloadImageByPath( const char *vfsPath )
{
	if ( !vfsPath || !vfsPath[0] || !tr.inited ) {
		return qfalse;
	}

	// Always clear the negative image cache so newly created files on disk
	// are immediately discoverable by future R_FindImageFile calls.
	R_ForgetMissingImages();

	// Offline IBL probe cubemaps (light/<map>_ibl_<n>_{prefilter,irradiance}.ktx2)
	// live in tr.cubemaps[] rather than the 2D image list.
	if ( R_DfwReloadIblProbeKtx2( vfsPath ) ) {
		return qtrue;
	}

	struct MatchedImage {
		image_t *image;
		df3::dfm::ImageAliasKind kind;
	};
	std::vector<MatchedImage> matches;
	for ( uint32_t i = 0; i < tr.images.count; ++i ) {
		image_t *img = tr.images.items[i];
		if ( !img || !img->imgName ) {
			continue;
		}
		if ( img->imgName[0] == '*' || img->imgName[0] == '_' ) {
			continue;
		}
		if ( img->flags & IMGFLAG_CUBEMAP ) {
			continue;
		}
		const df3::dfm::ImageAliasKind kind = df3::dfm::MatchImageAlias( img->imgName, vfsPath );
		if ( kind != df3::dfm::ImageAliasKind::None ) {
			matches.push_back( { img, kind } );
		}
	}

	if ( matches.empty() ) {
		return qfalse;
	}

	R_ImagePipeDrain();

	// AST-35: Support hot-reload of 2D .ktx2 textures directly without RGBA decode.
	{
		df3::ktx2::Image ktx;
		const qboolean loadedKtx2 = ( R_LoadKtx2ByName( vfsPath, ktx ) ||
			R_LoadKtx2ByName( matches[0].image->imgName, ktx ) ) ? qtrue : qfalse;
		if ( loadedKtx2 && vk_ktx2_format_supported( ktx.vkFormat ) ) {
			const int w = (int)ktx.width;
			const int h = (int)ktx.height;
			if ( w <= 0 || h <= 0 || ( w & ( w - 1 ) ) != 0 || ( h & ( h - 1 ) ) != 0 ) {
				CL_RefPrintf( PRINT_WARNING,
					"HotReload: refusing non-power-of-two (%dx%d) KTX2 '%s' - keeping last-known-good\n",
					w, h, vfsPath );
				return qfalse;
			}
			int reloaded = 0;
			for ( const MatchedImage &m : matches ) {
				image_t *img = m.image;
				img->width = w;
				img->height = h;
				vk_upload_ktx2_image( img, ktx );
				++reloaded;
			}
			CL_RefPrintf( PRINT_ALL, "HotReload: reloaded KTX2 '%s' (%dx%d, fmt=%u, %zu mips, %d slot%s)\n",
				vfsPath, w, h, ktx.vkFormat, ktx.levels.size(), reloaded, reloaded == 1 ? "" : "s" );
			return qtrue;
		}
	}

	byte *pic = nullptr;
	int width = 0;
	int height = 0;
	R_LoadImage( vfsPath, &pic, &width, &height );
	if ( !pic ) {
		// Fallback to the first matched image's original name if needed.
		R_LoadImage( matches[0].image->imgName, &pic, &width, &height );
	}
	if ( !pic ) {
		CL_RefPrintf( PRINT_WARNING, "HotReload: failed to decode '%s' - keeping last-known-good image\n", vfsPath );
		return qfalse;
	}

	if ( width <= 0 || height <= 0 || ( width & ( width - 1 ) ) != 0 || ( height & ( height - 1 ) ) != 0 ) {
		CL_RefPrintf( PRINT_WARNING,
			"HotReload: refusing non-power-of-two (%dx%d) image '%s' - keeping last-known-good\n",
			width, height, vfsPath );
		R_ImageFreePixels( pic );
		return qfalse;
	}

	int reloaded = 0;
	for ( const MatchedImage &m : matches ) {
		image_t *img = m.image;
		img->width = width;
		img->height = height;
		vk_upload_image( img, pic );
		++reloaded;
	}

	R_ImageFreePixels( pic );

	CL_RefPrintf( PRINT_ALL, "HotReload: reloaded image '%s' (%dx%d, %d slot%s)\n",
		vfsPath, width, height, reloaded, reloaded == 1 ? "" : "s" );
	return qtrue;
}

image_t *R_FindImageFile( const char *name, imgFlags_t flags, uint32_t type ){
        image_t		*image;
        int			hash;

		if (!name)
		{
			return nullptr;
		}
		while ( name[0] == '/' || name[0] == '\\' )
		{
			++name;
		}
		if ( !name[0] )
		{
			return nullptr;
		}

		// The same horribleness reaches a listen server, which is every
		// single-player game.
		if ( !tr.inited )
		{
			return nullptr;
		}

        hash = generateHashValue(name);

        //
        // see if the image is already loaded
        for (image = hashTable[hash]; image; image = image->next) {
            if (!Q_stricmp(name, image->imgName)) {
                // the white image can be used with any set of parms, but other mismatches are errors
                if (strcmp(name, "*white")) {
                    if (image->flags != flags) {
                        CL_RefPrintf(PRINT_DEVELOPER, "WARNING: reused image %s with mixed flags (%i vs %i)\n", name, image->flags, flags);
                    }
                }
                R_ImageTouched( image );
                return image;
            }
        }

        //
        // Read it, and hand the image out before the pixels arrive when that is
        // possible - LOAD-01. The power-of-two refusal, r_mapGreyScale and the
        // creation itself all moved into tr_image_pipe.cpp, which has both
        // paths: it still decodes first and creates after for a file whose
        // header this engine does not recognise.
        //
        return R_ImagePipeLoad( name, flags, type );
}

qboolean vk_create_normal_texture( shaderStage_t *stage, const char *name, imgFlags_t flags )
{
	switch ( stage->normalMapType ) {
		case PHYS_NORMAL:
		case PHYS_NORMALHEIGHT:
			break;
		default:
			return qfalse;
	}

	// A normal map is three numbers per texel, not a colour; keep trilinear + aniso (ART-01).
	stage->normalMap = R_FindImageFile( name, flags | IMGFLAG_LINEAR | IMGFLAG_SMOOTH_FILTER, stage->normalMapType );

	if ( !stage->normalMap )
		return qfalse;

	stage->vk_pbr_flags |= PBR_HAS_NORMALMAP;

	if ( stage->normalScale[0] == 0.0f && stage->normalScale[1] == 0.0f ) {
		stage->normalScale[0] = r_baseNormalX->value;
		stage->normalScale[1] = r_baseNormalY->value;
	}
	stage->normalScale[2] = 1.0f;
	if ( stage->normalScale[3] == 0.0f ) {
		stage->normalScale[3] = r_baseParallax->value;
	}
	
	return qtrue;
}

qboolean vk_create_phyisical_texture( shaderStage_t *stage, const char *name, imgFlags_t flags )
{
	if ( !name || !name[0] )
		return qfalse;

	switch ( stage->physicalMapType ) {
		case PHYS_RMO:
		case PHYS_RMOS:
		case PHYS_MOXR:
		case PHYS_MOSR:
		case PHYS_ORM:
		case PHYS_ORMS:
			break;
		default:
			return qfalse;
	}

	// MAT-05 / FIX-06: load linear ORM/RMO physical maps with smooth trilinear filtering
	// (matching normalMap) so roughness/metallic never point-sample sparkle on metal grates.
	stage->physicalMap = R_FindImageFile( name, flags | IMGFLAG_LINEAR | IMGFLAG_SMOOTH_FILTER, stage->physicalMapType );
	if ( !stage->physicalMap )
		return qfalse;

	switch ( stage->physicalMapType )
	{
		case PHYS_RMOS:
		case PHYS_MOSR:
		case PHYS_ORMS:
			stage->specularScale[1] = 1.0f;	// Don't scale base specular
			break;
		default:
			stage->specularScale[1] = 0.5f; // Base dielectric F0 = 0.04 (shader base 0.08)
			break;
	}

	stage->specularScale[0] =
	stage->specularScale[2] =
	stage->specularScale[3] = 1.0f;

	stage->vk_pbr_flags |= PBR_HAS_PHYSICALMAP;
	return qtrue;
}


void RE_UploadCinematic( int cols, int rows, const byte *data, int client, qboolean dirty )
{
	image_t *image;

    if ( !tr.scratchImage[client] ) {
		tr.scratchImage[client] = R_CreateImage(va("*scratch%i", client), (byte*)data, cols, rows, 
			IMGFLAG_CLAMPTOEDGE | IMGFLAG_RGB | IMGFLAG_NOSCALE | IMGFLAG_NO_COMPRESSION, 0, 0);
		return;
    }

    image = tr.scratchImage[client];

    // if the scratchImage isn't in the format we want, specify it as a new texture
    if ( cols != image->width || rows != image->height )  {
		image->width = image->uploadWidth = cols;
		image->height = image->uploadHeight = rows;

		vk_create_image( image, cols, rows, 1 );
		vk_upload_image_data( image, 0, 0, cols, rows, 1, (byte*)data, cols * rows * 4, qfalse );

    }
    else if (dirty)
    {
        vk_upload_image_data( image, 0, 0, cols, rows, 1, (byte*)data, cols * rows * 4, qtrue );
    }

    vk_bind( image );
}

static int Hex( char c )
{
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'A' && c <= 'F') {
		return 10 + c - 'A';
	}
	if (c >= 'a' && c <= 'f') {
		return 10 + c - 'a';
	}

	return -1;
}

/*
==================
R_BuildDefaultImage

Create solid color texture from following input formats (hex):
#rgb
#rrggbb
==================
*/
static qboolean R_BuildDefaultImage( const char *format ) {
	byte data[DEFAULT_SIZE][DEFAULT_SIZE][4];
	byte color[4];
	int i, len, hex[6];
	int x, y;

	if (*format++ != '#') {
		return qfalse;
	}

	len = (int)strlen(format);
	if (len <= 0 || len > 6) {
		return qfalse;
	}

	for (i = 0; i < len; i++) {
		hex[i] = Hex(format[i]);
		if (hex[i] == -1) {
			return qfalse;
		}
	}

	switch (len) {
	case 3: // #rgb
		color[0] = hex[0] << 4 | hex[0];
		color[1] = hex[1] << 4 | hex[1];
		color[2] = hex[2] << 4 | hex[2];
		color[3] = 255;
		break;
	case 6: // #rrggbb
		color[0] = hex[0] << 4 | hex[1];
		color[1] = hex[2] << 4 | hex[3];
		color[2] = hex[4] << 4 | hex[5];
		color[3] = 255;
		break;
	default: // unsupported format
		return qfalse;
	}

	for (y = 0; y < DEFAULT_SIZE; y++) {
		for (x = 0; x < DEFAULT_SIZE; x++) {
			data[x][y][0] = color[0];
			data[x][y][1] = color[1];
			data[x][y][2] = color[2];
			data[x][y][3] = color[3];
		}
	}

	tr.defaultImage = R_CreateImage("*default", (byte *)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGFLAG_MIPMAP, 0, 0);

	return qtrue;
}

static void R_CreateDefaultImage( void )
{
	uint32_t x;
	byte data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	vk_debug("%s \n", __func__);

	if (r_defaultImage->string[0])
	{
		// build from format
		if (R_BuildDefaultImage(r_defaultImage->string))
			return;

		// load from external file
		tr.defaultImage = R_FindImageFile( r_defaultImage->string, IMGFLAG_MIPMAP | IMGFLAG_PICMIP, 0 );
		if (tr.defaultImage)
			return;
	}

	// the default image will be a box, to allow you to see the mapping coordinates
	Com_Memset(data, 32, sizeof(data));

	for (x = 0; x < DEFAULT_SIZE; x++)
	{
		data[0][x][0] =
		data[0][x][1] =
		data[0][x][2] =
		data[0][x][3] = 255;

		data[x][0][0] =
		data[x][0][1] =
		data[x][0][2] =
		data[x][0][3] = 255;

		data[DEFAULT_SIZE - 1][x][0] =
		data[DEFAULT_SIZE - 1][x][1] =
		data[DEFAULT_SIZE - 1][x][2] =
		data[DEFAULT_SIZE - 1][x][3] = 255;

		data[x][DEFAULT_SIZE - 1][0] =
		data[x][DEFAULT_SIZE - 1][1] =
		data[x][DEFAULT_SIZE - 1][2] =
		data[x][DEFAULT_SIZE - 1][3] = 255;
	}

	tr.defaultImage = R_CreateImage("*default", (byte*)data, DEFAULT_SIZE, DEFAULT_SIZE, IMGFLAG_MIPMAP, 0, 0);
}

static void R_CreateDlightImage( void )
{
    int		width, height;
    byte	*pic;

	vk_debug("%s \n", __func__);

    R_LoadImage("gfx/2d/dlight", &pic, &width, &height);
    if (pic)
    {
        // A falloff table, not a picture.
        tr.dlightImage = R_CreateImage("*dlight", pic, width, height, IMGFLAG_CLAMPTOEDGE | IMGFLAG_LINEAR, 0, 0);
        R_ImageFreePixels(pic);
    }
    else
    {	// if we dont get a successful load
        int		x, y;
        byte	data[DLIGHT_SIZE][DLIGHT_SIZE][4];
        int		b;

        // make a centered inverse-square falloff blob for dynamic lighting
        for (x = 0; x < DLIGHT_SIZE; x++) {
            for (y = 0; y < DLIGHT_SIZE; y++) {
                float	d;

                d = (DLIGHT_SIZE / 2 - 0.5f - x) * (DLIGHT_SIZE / 2 - 0.5f - x) +
                    (DLIGHT_SIZE / 2 - 0.5f - y) * (DLIGHT_SIZE / 2 - 0.5f - y);
                b = 4000 / d;
                if (b > 255) {
                    b = 255;
                }
                else if (b < 75) {
                    b = 0;
                }
                data[y][x][0] =
                    data[y][x][1] =
                    data[y][x][2] = b;
                data[y][x][3] = 255;
            }
        }
        tr.dlightImage = R_CreateImage("*dlight", (byte*)data, DLIGHT_SIZE, DLIGHT_SIZE, IMGFLAG_CLAMPTOEDGE | IMGFLAG_LINEAR, 0, 0);
    }
}

static void R_CreateFogImage( void )
{
    int		x, y;
    byte	*data;
    float	d;

	vk_debug("%s \n", __func__);

    data = (unsigned char*)R_Hunk_AllocateTempMemory(FOG_S * FOG_T * 4);

    // S is distance, T is depth
    for (x = 0; x < FOG_S; x++) {
        for (y = 0; y < FOG_T; y++) {
            d = R_FogFactor((x + 0.5f) / FOG_S, (y + 0.5f) / FOG_T);

            data[(y * FOG_S + x) * 4 + 0] =
            data[(y * FOG_S + x) * 4 + 1] =
            data[(y * FOG_S + x) * 4 + 2] = 255;
            data[(y * FOG_S + x) * 4 + 3] = 255 * d;
        }
    }

    // The fog table is a table.
    tr.fogImage = R_CreateImage("*fog", data, FOG_S, FOG_T, IMGFLAG_CLAMPTOEDGE | IMGFLAG_LINEAR, 0, 0);
    R_Hunk_FreeTempMemory(data);
}

/*
==================
R_CreateBuiltinImages
==================
*/
// R_CreateCrosshairImage
#define CROSSHAIR_SIZE 64

static void R_CreateCrosshairImage( void )
{
	byte	data[CROSSHAIR_SIZE][CROSSHAIR_SIZE][4];
	int		x, y;

	const float centre = ( CROSSHAIR_SIZE - 1 ) * 0.5f;
	const float radius = CROSSHAIR_SIZE * 0.5f - 1.0f;

	for ( y = 0; y < CROSSHAIR_SIZE; y++ ) {
		for ( x = 0; x < CROSSHAIR_SIZE; x++ ) {
			const float dx = (float)x - centre;
			const float dy = (float)y - centre;
			const float d  = sqrtf( dx * dx + dy * dy );

			// One texel of feather. Sampled up to a dot a few pixels across
			// this is what stops the edge looking like a staircase, and it
			// costs nothing because the image is built once.
			float a = radius - d;
			if ( a > 1.0f ) a = 1.0f;
			if ( a < 0.0f ) a = 0.0f;

			data[y][x][0] = 255;
			data[y][x][1] = 255;
			data[y][x][2] = 255;
			data[y][x][3] = (byte)( a * 255.0f );
		}
	}

	// The same flags RE_RegisterShaderNoMip asks R_FindImageFile for, so that
	// looking it up by name is an exact match rather than a mismatch warning.
	tr.crosshairImage = R_CreateImage( "*crosshair", (byte *)data,
		CROSSHAIR_SIZE, CROSSHAIR_SIZE, IMGFLAG_CLAMPTOEDGE, 0, 0 );
}

static void R_CreateBuiltinImages( void ) {
	int		x, y;
	byte	data[DEFAULT_SIZE][DEFAULT_SIZE][4];

	vk_debug("%s \n", __func__);

	R_CreateDefaultImage();

	// we use a solid white image instead of disabling texturing
	Com_Memset(data, 255, sizeof(data));
	tr.whiteImage = R_CreateImage("*white", (byte*)data, 8, 8, IMGFLAG_NONE, 0, 0);

	Com_Memset(data, 0, sizeof(data));
	tr.blackImage = R_CreateImage("*black", (byte*)data, 8, 8, IMGFLAG_NONE, 0, 0);

	// FX-06: Analytical SMAA 1x Area (80x80) and Search (16x16) linear RGBA8 LUTs.
	{
		const imgFlags_t lutFlags = (imgFlags_t)( IMGFLAG_LINEAR | IMGFLAG_CLAMPTOEDGE
			| IMGFLAG_NO_COMPRESSION | IMGFLAG_NOLIGHTSCALE | IMGFLAG_NOSCALE );
		std::vector<uint8_t> areaRgba( df3::smaa::kAreaWidth * df3::smaa::kAreaHeight * 4 );
		df3::smaa::BuildAreaLutRgba8( areaRgba.data() );
		tr.smaaAreaImage = R_CreateImage( "*smaaAreaLut", areaRgba.data(),
			df3::smaa::kAreaWidth, df3::smaa::kAreaHeight, lutFlags, 0, 0 );

		std::vector<uint8_t> searchRgba( df3::smaa::kSearchWidth * df3::smaa::kSearchHeight * 4 );
		df3::smaa::BuildSearchLutRgba8( searchRgba.data() );
		tr.smaaSearchImage = R_CreateImage( "*smaaSearchLut", searchRgba.data(),
			df3::smaa::kSearchWidth, df3::smaa::kSearchHeight, lutFlags, 0, 0 );

		// VOL-27: 64x64 tiled linear blue-noise dither LUT for sun godrays raymarch.
		std::vector<uint8_t> blueRgba( df3::godrays::kBlueNoiseSize * df3::godrays::kBlueNoiseSize * 4 );
		df3::godrays::BuildBlueNoise64Rgba8( blueRgba.data() );
		tr.blueNoiseImage = R_CreateImage( "*blueNoise64", blueRgba.data(),
			df3::godrays::kBlueNoiseSize, df3::godrays::kBlueNoiseSize, lutFlags, 0, 0 );
	}

	// with overbright bits active, we need an image which is some fraction of full color,
	// for default lightmaps, etc
	for ( x = 0; x < DEFAULT_SIZE; x++ ) {
		for ( y = 0; y < DEFAULT_SIZE; y++ ) {
			data[y][x][0] =
			data[y][x][1] =
			data[y][x][2] = tr.identityLightByte;
			data[y][x][3] = 255;
		}
	}
	tr.identityLightImage = R_CreateImage("*identityLight", (byte*)data, 8, 8, IMGFLAG_NONE, 0, 0);

	//for ( x = 0; x < ARRAY_LEN( tr.scratchImage ); x++ ) {
		// scratchimage is usually used for cinematic drawing
		//tr.scratchImage[x] = R_CreateImage( "*scratch", (byte*)data, DEFAULT_SIZE, DEFAULT_SIZE,
		//	IMGFLAG_PICMIP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_RGB );
	//}

	tr.emptyCubemap = R_CreateImage( "*emptyCubemap", nullptr, 1, 1, IMGFLAG_CUBEMAP, vk.color_format, 0 );
	{
		byte whiteVoxel[4] = { 255, 255, 255, 255 };
		tr.empty3dImage = R_CreateImage3D( "*empty3d", whiteVoxel, 1, 1, 1 );
	}
	{
		df3::lut::Lut3DData idLut = df3::lut::BuildIdentityLut( 16 );
		tr.identityLutImage = R_CreateImage3D( "*identityLut3d", idLut.rgba8.data(),
			idLut.size, idLut.size, idLut.size );
	}

	// The sky binding on the uniform set has to point at a cube from the moment
	// the descriptors are first written, which is before any map is loaded.
	tr.skyCubeImage = tr.emptyCubemap;
	tr.skyCubeIsMap = qfalse;
#ifdef VK_CUBEMAP
	Com_Memset( &tr.skyIblCubemap, 0, sizeof( tr.skyIblCubemap ) );
#endif
	vk_update_sky_cube_descriptor();
	// Re-run attachment descriptor writes now that tr.whiteImage exists so
	// fallback bindings (VK_DESC_UNIFORM_SHADOW_BINDING, VK_DESC_UNIFORM_AO_BINDING)
	// are always populated even when shadow maps or AO are off at startup (FX-12).
	vk_update_attachment_descriptors();

	R_CreateDlightImage();
	R_CreateCrosshairImage();
	R_CreateFogImage();
}

// R_LoadWaterImages
void R_LoadWaterImages( void )
{
	static const imgFlags_t flags = (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_NOLIGHTSCALE
		| IMGFLAG_NO_COMPRESSION | IMGFLAG_NOSCALE );

	// Both are height and slope fields sampled as numbers, not colour.
	tr.waterSwellImage = R_FindImageFile( "texture/water_swell", flags | IMGFLAG_LINEAR | IMGFLAG_SMOOTH_FILTER, 0 );
	tr.waterRippleImage = R_FindImageFile( "texture/water_ripple", flags | IMGFLAG_LINEAR | IMGFLAG_SMOOTH_FILTER, 0 );

	if ( !tr.waterSwellImage || !tr.waterRippleImage ) {
		CL_RefPrintf( PRINT_WARNING, "WARNING: the water normal maps are missing "
			"from texture/. Liquids will be drawn flat. They are built by "
			"tools/watergen/build_water.py and shipped in assets/texture.\n" );

		if ( !tr.waterSwellImage )
			tr.waterSwellImage = tr.whiteImage;

		if ( !tr.waterRippleImage )
			tr.waterRippleImage = tr.whiteImage;
	}
}

void R_InitImages( void )
{
	vk_debug("Initialize images \n");

	// Whatever was not on disk a moment ago may be now: a pk3 could have been
	// added, fs_game could have changed. The negative cache is per-init - see
	// R_ForgetMissingImages.
	R_ForgetMissingImages();

	// And the decode gap's window is this load, not the stretch since the last
	// report - LOAD-01. See the note above R_ImageDecodeGapReset.
	R_ImageDecodeGapReset();

	// NOT WHEN THE PICTURES WERE KEPT - LOAD-07. The table is what makes a kept
	// image findable; clearing it would leave every one of them alive, holding
	// its descriptor slot, and invisible - so the next map would load them all
	// again AND keep the originals.
	if ( !tr_imagesCarried ) {
		Com_Memset(hashTable, 0, sizeof(hashTable));
	}

    // build brightness translation tables
    R_SetColorMappings();

	// create default texture and white texture
	R_CreateBuiltinImages();

	R_LoadWaterImages();

	vk_update_post_process_pipelines();
}