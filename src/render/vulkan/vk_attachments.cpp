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
#include "vk_backdrop_blur.h"
#include "rg_graph.h"
#include "vk_frame_plan.h"

#include <vector>

typedef struct vk_attach_desc_s {
    VkImage                 descriptor;
    VkImageView             *image_view;
    VkImageViewType         viewType;
    VkImageUsageFlags       usage;
    VkMemoryRequirements    reqs;
    uint32_t                memoryTypeIndex;
    VkDeviceSize            memory_offset;
    VkImageAspectFlags      aspect_flags;
    VkAccessFlags           access_flags;
    VkImageLayout           image_layout;
    VkFormat                image_format;
    uint32_t                mip_levels;
    rg::FrameResourceRole   role;           // RG-28: logical frame graph role (Persistent = dedicated memory)
} vk_attach_desc_t;

// Logical role of the next attachment(s) created in vk_create_attachments.
// Lifetimes and memory aliasing are derived from the canonical whole-frame
// rg::Graph in vk_frame_plan.h rather than hand-coded island IDs (RG-28).
static rg::FrameResourceRole s_role = rg::FrameResourceRole::Persistent;

// One entry per attachment, and the same length as vk.image_memory, which holds
// one allocation per entry. Two arrays that must agree were sized by two
// different expressions until 21 August; see the note beside
// MAX_ATTACHMENTS_IN_POOL.
static vk_attach_desc_t attachments[MAX_ATTACHMENTS_IN_POOL];
static uint32_t num_attachments = 0;

static void vk_clear_attachment_pool( void )
{
    num_attachments = 0;
}

static void vk_alloc_attachment_memory( void )
{
    VkImageViewCreateInfo view_desc;
    VkCommandBuffer command_buffer;
    uint32_t i;
    int layer;

    if (num_attachments == 0) {
        return;
    }

    if (vk.image_memory_count >= ARRAY_LEN(vk.image_memory)) {
        Com_Error(ERR_DROP, "vk.image_memory_count == %i", (int)ARRAY_LEN(vk.image_memory));
    }

    // Each attachment gets its own VMA allocation. The pool this replaces
    // packed them all into one VkDeviceMemory with offsets computed by hand,
    // intersecting memoryTypeBits across every attachment so that one
    // incompatible entry constrained the rest.
    //
    // Except the islands' (RG-04): those are planned together below.
    for (i = 0; i < num_attachments; i++) {
        if (attachments[i].role != rg::FrameResourceRole::Persistent) {
            continue;
        }
        if (vk.image_memory_count >= ARRAY_LEN(vk.image_memory)) {
            Com_Error(ERR_DROP, "Vulkan: no allocation slot for attachment %i, vk.image_memory holds %i",
                i, (int)ARRAY_LEN(vk.image_memory));
            return;
        }

        const qboolean transient =
            (attachments[i].usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) ? qtrue : qfalse;

        VmaAllocation allocation = VK_NULL_HANDLE;
        if (!vk_alloc_image_memory(attachments[i].descriptor, transient, &allocation,
                                   va("attachment %i", i))) {
            // Deliberately not "out of memory": the allocator has already
            // printed the actual result code, and guessing the cause here sent
            // a whole debugging session looking at a heap that was empty.
            Com_Error(ERR_DROP, "Vulkan: could not allocate attachment %i, see the message above", i);
            return;
        }

        vk.image_memory[vk.image_memory_count++] = allocation;
    }

    // Transient attachments planned together from the canonical whole-frame
    // rg::Graph lifetimes (vk_frame_plan.h, RG-28).
    {
        std::vector<rg::FrameAttachmentMemoryReq> requests;
        for (i = 0; i < num_attachments; i++) {
            if (attachments[i].role == rg::FrameResourceRole::Persistent) {
                continue;
            }
            rg::FrameAttachmentMemoryReq r;
            r.role = attachments[i].role;
            r.size = attachments[i].reqs.size;
            r.alignment = attachments[i].reqs.alignment;
            r.memoryTypeBits = attachments[i].reqs.memoryTypeBits;
            r.attachmentIndex = i;
            requests.push_back(r);
        }

        rg::FrameAliasPlan plan;
        if (!requests.empty() && rg::PlanFrameAttachmentAliases(requests, plan)) {
            for (uint32_t b = 0; b < plan.blocks.size(); b++) {
                VkImage images[MAX_ATTACHMENTS_IN_POOL];
                VkMemoryRequirements reqs;
                uint32_t count = 0;

                for (const uint32_t m : plan.blocks[b].members) {
                    images[count++] = attachments[plan.requestAttachmentIndices[m]].descriptor;
                }
                reqs.size = plan.blocks[b].size;
                reqs.alignment = plan.blocks[b].alignment;
                reqs.memoryTypeBits = plan.blocks[b].memoryTypeBits;

                if (vk.image_memory_count >= ARRAY_LEN(vk.image_memory)) {
                    Com_Error(ERR_DROP, "Vulkan: no allocation slot for aliased block %u", b);
                    return;
                }

                VmaAllocation allocation = VK_NULL_HANDLE;
                if (!vk_alloc_aliased_image_memory(images, count, &reqs, &allocation, va("aliased attachments %u", b))) {
                    Com_Error(ERR_DROP, "Vulkan: could not allocate aliased block %u, see the message above", b);
                    return;
                }
                vk.image_memory[vk.image_memory_count++] = allocation;
            }

            CL_RefPrintf(PRINT_ALL, "Vulkan: %u attachment(s) share %u block(s), %u KiB rather than %u KiB\n",
                (unsigned)plan.requestAttachmentIndices.size(), (unsigned)plan.blocks.size(),
                (unsigned)(plan.aliasedBytes / 1024), (unsigned)(plan.separateBytes / 1024));
        }
    }

    for ( i = 0; i < num_attachments; i++ ) {
        VkImageViewType viewType = attachments[i].viewType; // preserve original type

        layer = 0;
        while ( qtrue ) {
            // create color image view
            view_desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            view_desc.pNext = nullptr;
            view_desc.flags = 0;
            view_desc.image = attachments[i].descriptor;
            view_desc.viewType = viewType;
            view_desc.format = attachments[i].image_format;
            view_desc.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
            view_desc.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
            view_desc.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
            view_desc.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
            view_desc.subresourceRange.aspectMask = attachments[i].aspect_flags;
            view_desc.subresourceRange.baseMipLevel = 0;
            view_desc.subresourceRange.levelCount = attachments[i].mip_levels;
            view_desc.subresourceRange.baseArrayLayer = MAX( ( layer - 1 ), 0 );
            view_desc.subresourceRange.layerCount = ( viewType == VK_IMAGE_VIEW_TYPE_CUBE ) ? 6 : 1;

            VK_CHECK(vkCreateImageView(vk.device, &view_desc, nullptr, attachments[i].image_view + layer));
        
            // discard if not a cube or the 6th face/layer view has been created
            if ( attachments[i].viewType != VK_IMAGE_VIEW_TYPE_CUBE || layer == 6 )
                break;

            // create a view for each face/layer with view type VK_IMAGE_VIEW_TYPE_2D
            viewType = VK_IMAGE_VIEW_TYPE_2D;
            layer++;
        }
    }

    // perform layout transition (and initialize scene_color_image to black so
    // views with doCopy == qfalse never observe uninitialized memory).
    command_buffer = vk_begin_command_buffer();
    for (i = 0; i < num_attachments; i++) {
        if ( attachments[i].descriptor == vk.scene_color_image &&
             ( attachments[i].usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT ) != 0 ) {
            VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
            VkImageSubresourceRange range{};
            range.aspectMask = attachments[i].aspect_flags;
            range.levelCount = attachments[i].mip_levels;
            range.layerCount = 1;
            vk_record_image_layout_transition( command_buffer,
                attachments[i].descriptor,
                attachments[i].aspect_flags,
                VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                0, 0 );
            vkCmdClearColorImage( command_buffer, attachments[i].descriptor,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range );
            vk_record_image_layout_transition( command_buffer,
                attachments[i].descriptor,
                attachments[i].aspect_flags,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                attachments[i].image_layout,
                0, 0 );
        } else {
            vk_record_image_layout_transition( command_buffer, 
                attachments[i].descriptor, 
                attachments[i].aspect_flags,
                VK_IMAGE_LAYOUT_UNDEFINED,
                attachments[i].image_layout, 
                0, 0 );
        }
    }
    vk_end_command_buffer( command_buffer, __func__ );

    num_attachments = 0;
}

static void vk_get_image_memory_requirements( VkImage image, VkMemoryRequirements *memory_requirements )
{
    if (vk.dedicatedAllocation) {
        VkMemoryRequirements2KHR memory_requirements2;
        VkImageMemoryRequirementsInfo2KHR image_requirements2;
        VkMemoryDedicatedRequirementsKHR mem_req2;

        Com_Memset(&mem_req2, 0, sizeof(mem_req2));
        mem_req2.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS_KHR;

        image_requirements2.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2_KHR;
        image_requirements2.image = image;
        image_requirements2.pNext = nullptr;

        Com_Memset(&memory_requirements2, 0, sizeof(memory_requirements2));
        memory_requirements2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2_KHR;
        memory_requirements2.pNext = &mem_req2;

        vkGetImageMemoryRequirements2KHR(vk.device, &image_requirements2, &memory_requirements2);

        *memory_requirements = memory_requirements2.memoryRequirements;
    }
    else {
        vkGetImageMemoryRequirements(vk.device, image, memory_requirements);
    }
}

static void vk_add_attachment_desc( VkImage desc, VkImageView *image_view, VkImageUsageFlags usage, VkMemoryRequirements *reqs, 
    VkFormat image_format, VkImageAspectFlags aspect_flags, VkImageLayout image_layout, VkImageViewType view_type,
    uint32_t mip_levels )
{
    if (num_attachments >= ARRAY_LEN(attachments)) {
        // Name the ceiling as well as the count. "Overflow" alone does not say
        // whether the pool is a line too small or the caller is in a loop.
        Com_Error(ERR_FATAL, "Vulkan: attachment %i does not fit, the pool holds %i - see MAX_ATTACHMENTS_IN_POOL",
            num_attachments, (int)ARRAY_LEN(attachments));
    }
    else {
        attachments[num_attachments].descriptor = desc;
        attachments[num_attachments].image_view = image_view;
        attachments[num_attachments].viewType = view_type;
        attachments[num_attachments].usage = usage;
        attachments[num_attachments].reqs = *reqs;
        attachments[num_attachments].aspect_flags = aspect_flags;
        attachments[num_attachments].image_layout = image_layout;
        attachments[num_attachments].image_format = image_format;
        attachments[num_attachments].mip_levels = mip_levels;
        attachments[num_attachments].memory_offset = 0;
        attachments[num_attachments].role = s_role;
        num_attachments++;
    }
}

// mip_levels above one is for the one attachment that is sampled with a level of
// detail rather than as a flat picture: the refraction extract, where roughness
// picks how blurred the transmitted image is.
static void create_color_attachment( uint32_t width, uint32_t height, VkSampleCountFlagBits samples, VkFormat format,
    VkImageUsageFlags usage, VkImage *image, VkImageView *image_view, VkImageLayout image_layout, qboolean multisample, 
    VkImageCreateFlags flags, uint32_t mip_levels = 1 )
{
    VkImageCreateInfo desc;
    VkMemoryRequirements memory_requirements;

    if (multisample && !(usage & VK_IMAGE_USAGE_SAMPLED_BIT))
        usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;

    vk_debug("Create color image: %d x %d. \n", width, height);

    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = flags;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = mip_levels;
    desc.arrayLayers = ( flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT ) ? 6 : 1;
    desc.samples = samples;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.usage = usage;
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = nullptr;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VK_CHECK(vkCreateImage(vk.device, &desc, nullptr, image));

    vk_get_image_memory_requirements(*image, &memory_requirements);

    VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D;

    if ( flags & VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT )
        view_type = VK_IMAGE_VIEW_TYPE_CUBE;

    vk_add_attachment_desc( *image, image_view, usage, &memory_requirements, format, VK_IMAGE_ASPECT_COLOR_BIT, image_layout, view_type, mip_levels );
}

// Where the scene depth ends up once it can be sampled: a single-sample
// R32_SFLOAT colour image, one value per pixel, written by a full-screen pass
// that reads the real depth attachment.
static void create_scene_depth_image( uint32_t width, uint32_t height,
    VkImage *image, VkImageView *image_view )
{
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R32_SFLOAT,
        usage, image, image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
}

static void create_depth_attachment( uint32_t width, uint32_t height, VkSampleCountFlagBits samples, 
    VkImage *image, VkImageView *image_view, qboolean allowTransient, qboolean allowCopy = qfalse )
{
    VkImageCreateInfo desc;
    VkMemoryRequirements memory_requirements;
    VkImageAspectFlags image_aspect_flags;

    vk_debug("Create depth image: %d x %d. \n", width, height);
  
    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = 0;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = vk.depth_format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = 1;
    desc.samples = samples;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
	desc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	if ( allowTransient ) {
		desc.usage |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
	}
	// Only the main depth buffer is ever read as a texture, and only when
	// something wants the scene depth. Adding the flag to all three would ask
	// the driver to give up whatever it does for an attachment that never
	// leaves the tile, on two images that are never read at all.
	if ( allowCopy ) {
		desc.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
	}
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = nullptr;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    image_aspect_flags = VK_IMAGE_ASPECT_DEPTH_BIT;
    if ( glConfig.stencilBits > 0 )
        image_aspect_flags |= VK_IMAGE_ASPECT_STENCIL_BIT;

    VK_CHECK(vkCreateImage(vk.device, &desc, nullptr, image));

    vk_get_image_memory_requirements(*image, &memory_requirements);


    vk_add_attachment_desc( *image, image_view, desc.usage, &memory_requirements, vk.depth_format, image_aspect_flags, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_VIEW_TYPE_2D, 1 );
}

// The shadow atlas: one depth image holding six square tiles, written from a
// light's point of view and read as a texture.
static void create_shadow_attachment( uint32_t width, uint32_t height )
{
    VkImageCreateInfo       desc;
    VkMemoryRequirements    memory_requirements;

    vk_debug( "Create shadow map: %d x %d. \n", width, height );

    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = 0;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = vk.shadow_format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = 1;
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.tiling = VK_IMAGE_TILING_OPTIMAL;
    desc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = nullptr;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VK_CHECK( vkCreateImage( vk.device, &desc, nullptr, &vk.shadowMap.depth_image ) );

    vk_get_image_memory_requirements( vk.shadowMap.depth_image, &memory_requirements );

    // Left in DEPTH_STENCIL_READ_ONLY_OPTIMAL rather than the attachment
    // layout: this image spends most of its life being read, the pass that
    // writes it says so in its own attachment description, and a layout that
    // matches the pass's final one is one transition that never has to happen.
    vk_add_attachment_desc( vk.shadowMap.depth_image, &vk.shadowMap.depth_image_view, desc.usage,
        &memory_requirements, vk.shadow_format, VK_IMAGE_ASPECT_DEPTH_BIT,
        VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_IMAGE_VIEW_TYPE_2D, 1 );
}

void vk_create_attachments( void )
{
    uint32_t i;

    vk_clear_attachment_pool();

    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    if ( vk.bloomActive ) {
        uint32_t width = MAX( 1u, (uint32_t)gls.captureWidth / 2u );
        uint32_t height = MAX( 1u, (uint32_t)gls.captureHeight / 2u );

        // FX-08: 5-mip CoD:AW pyramid (1/2, 1/4, 1/8, 1/16, 1/32 of capture size).
        for ( i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
            s_role = static_cast<rg::FrameResourceRole>( static_cast<uint8_t>( rg::FrameResourceRole::BloomMip0 ) + i );
            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.bloom_format,
                usage, &vk.bloom_image[i], &vk.bloom_image_view[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            width = MAX( 1u, width / 2u );
            height = MAX( 1u, height / 2u );
        }

        s_role = rg::FrameResourceRole::Persistent;
    }

    // cubemap
    if ( vk.cubemapActive ) {
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

        create_color_attachment( REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            usage, &vk.cubeMap.color_image, &vk.cubeMap.color_image_view[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT );

        create_depth_attachment( REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE, VK_SAMPLE_COUNT_1_BIT,
                &vk.cubeMap.depth_image, &vk.cubeMap.depth_image_view, qtrue );
        
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }

        // post-processing / msaa-resolve
        create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
           usage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, &vk.color_image, &vk.color_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

        // Dedicated non-aliased allocation: reused across underwater, motion blur,
        // tonemap, and SMAA spanning DoF/Godrays/Bloom without aliasing hazards (C-02).
        if ( vk.tonemapActive ) {
            s_role = rg::FrameResourceRole::Persistent;
            create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.tonemap.image, &vk.tonemap.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }

        // THE OCCLUSION TERM, at two channels and not always at the size of
        // the frame.
        if ( vk.aoActive ) {
            // The size is worked out HERE as well as when the setting moves,
            // because this is what runs when the WINDOW changes - and a resize
            // does not touch r_aoHalf, so the setting alone cannot know the
            // answer. See vk_ao_size.
            vk_ao_size();

            create_color_attachment( vk.aoWidth, vk.aoHeight, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.ao.image, &vk.ao.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

            // And the one the blur writes into. Same format and same size, so
            // the two pipelines that write them share one attachment format.
            create_color_attachment( vk.aoWidth, vk.aoHeight, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.aoBlur.image, &vk.aoBlur.image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
        }

        // FX-03: half-res disc bokeh DoF buffers, aliased via frame rg::Graph lifetimes
        // whenever resolved scene depth is available so r_dof can toggle live in cutscenes.
        vk.dofActive = qfalse;

    // smaa (FX-06)
    if ( vk.smaa.edges_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.smaa.edges_image, nullptr );
        vkDestroyImageView( vk.device, vk.smaa.edges_image_view, nullptr );
        vk.smaa.edges_image = VK_NULL_HANDLE;
        vk.smaa.edges_image_view = VK_NULL_HANDLE;
    }
    if ( vk.smaa.weights_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.smaa.weights_image, nullptr );
        vkDestroyImageView( vk.device, vk.smaa.weights_image_view, nullptr );
        vk.smaa.weights_image = VK_NULL_HANDLE;
        vk.smaa.weights_image_view = VK_NULL_HANDLE;
    }
    vk.smaaActive = qfalse;

    // godrays (VOL-27)
    if ( vk.godrays.raw_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.raw_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.raw_image_view, nullptr );
        vk.godrays.raw_image = VK_NULL_HANDLE;
        vk.godrays.raw_image_view = VK_NULL_HANDLE;
    }
    if ( vk.godrays.blur_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.blur_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.blur_image_view, nullptr );
        vk.godrays.blur_image = VK_NULL_HANDLE;
        vk.godrays.blur_image_view = VK_NULL_HANDLE;
    }
    vk.godraysActive = qfalse;
        if ( vk.softParticlesActive ) {
            vk.dof.width = MAX( 1u, (uint32_t)glConfig.vidWidth / 2u );
            vk.dof.height = MAX( 1u, (uint32_t)glConfig.vidHeight / 2u );
            s_role = rg::FrameResourceRole::DofCoc;
            create_color_attachment( vk.dof.width, vk.dof.height, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.dof.coc_image, &vk.dof.coc_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::DofBokeh;
            create_color_attachment( vk.dof.width, vk.dof.height, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.dof.bokeh_image, &vk.dof.bokeh_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::Persistent;
            vk.dofActive = qtrue;
        }

        // FX-06: spatial SMAA 1x edges + blend weights, aliased via frame rg::Graph lifetimes
        // whenever the tonemap scratch target exists so r_smaa can toggle live.
        vk.smaaActive = qfalse;

    // godrays (VOL-27)
    if ( vk.godrays.raw_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.raw_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.raw_image_view, nullptr );
        vk.godrays.raw_image = VK_NULL_HANDLE;
        vk.godrays.raw_image_view = VK_NULL_HANDLE;
    }
    if ( vk.godrays.blur_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.blur_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.blur_image_view, nullptr );
        vk.godrays.blur_image = VK_NULL_HANDLE;
        vk.godrays.blur_image_view = VK_NULL_HANDLE;
    }
    vk.godraysActive = qfalse;
        if ( vk.tonemapActive ) {
            s_role = rg::FrameResourceRole::SmaaEdges;
            create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R8G8_UNORM,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.smaa.edges_image, &vk.smaa.edges_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::SmaaWeights;
            create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.smaa.weights_image, &vk.smaa.weights_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::Persistent;
            vk.smaaActive = qtrue;
        }

        // VOL-27: half-res screen-space sun godrays buffers, aliased via frame rg::Graph.
        vk.godraysActive = qfalse;
        if ( vk.sceneDepthActive && vk.shadowMapActive ) {
            vk.godrays.width = MAX( 1u, (uint32_t)glConfig.vidWidth / 2u );
            vk.godrays.height = MAX( 1u, (uint32_t)glConfig.vidHeight / 2u );
            s_role = rg::FrameResourceRole::GodraysRaw;
            create_color_attachment( vk.godrays.width, vk.godrays.height, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.godrays.raw_image, &vk.godrays.raw_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::GodraysBlur;
            create_color_attachment( vk.godrays.width, vk.godrays.height, VK_SAMPLE_COUNT_1_BIT,
                VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.godrays.blur_image, &vk.godrays.blur_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            s_role = rg::FrameResourceRole::Persistent;
            vk.godraysActive = qtrue;
        }

        // UI-69: Dual Kawase menu backdrop blur pyramid (RGBA8, independent of r_bloom).
        {
            const df3::backdrop_blur::Chain chain = df3::backdrop_blur::ComputeChain(
                (uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, 1.0f );
            vk.backdropBlur.level_count = chain.levelCount;
            vk.backdropBlur.captured = qfalse;
            for ( i = 0; i < chain.levelCount; i++ ) {
                vk.backdropBlur.width[i] = chain.levels[i].width;
                vk.backdropBlur.height[i] = chain.levels[i].height;
                create_color_attachment( chain.levels[i].width, chain.levels[i].height,
                    VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    &vk.backdropBlur.image[i], &vk.backdropBlur.image_view[i],
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
            }
        }

        // PRF-04: FSR 1.0 EASU intermediate target (allocated only when r_upscale == 2).
        vk.upscaleActive = qfalse;
        vk.upscale.width = 0;
        vk.upscale.height = 0;
        if ( r_upscale && r_upscale->integer == 2 ) {
            const uint32_t dstW = ( gls.windowWidth > vk.blitX0 * 2 )
                ? (uint32_t)( gls.windowWidth - vk.blitX0 * 2 ) : (uint32_t)gls.windowWidth;
            const uint32_t dstH = ( gls.windowHeight > vk.blitY0 * 2 )
                ? (uint32_t)( gls.windowHeight - vk.blitY0 * 2 ) : (uint32_t)gls.windowHeight;
            if ( dstW > 0 && dstH > 0 ) {
                vk.upscale.width = dstW;
                vk.upscale.height = dstH;
                create_color_attachment( dstW, dstH, VK_SAMPLE_COUNT_1_BIT,
                    VK_FORMAT_R16G16B16A16_SFLOAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    &vk.upscale.easu_image, &vk.upscale.easu_image_view,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
                VK_SET_OBJECT_NAME( vk.upscale.easu_image, "fsr easu attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
                VK_SET_OBJECT_NAME( vk.upscale.easu_image_view, "fsr easu view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
                vk.upscaleActive = qtrue;
            }
        }

        // The scene, on its way to one pixel. Transfer both ways because every
        // level after the first is blitted from the level above it.
        if ( vk.tonemapActive ) {
            vk.tonemap.lum_mips = TONEMAP_LUM_MIPS;

            create_color_attachment( TONEMAP_LUM_SIZE, TONEMAP_LUM_SIZE, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
                VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                &vk.tonemap.lum_image, &vk.tonemap.lum_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                qfalse, 0, vk.tonemap.lum_mips );
        }

        // screenmap-msaa
        if ( vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT ) {
            create_color_attachment( vk.screenMapWidth, vk.screenMapHeight, (VkSampleCountFlagBits)vk.screenMapSamples, vk.color_format,
               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, &vk.screenMap.color_image_msaa, &vk.screenMap.color_image_view_msaa, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, qtrue, 0 );
        }

        // screenmap/msaa-resolve
        create_color_attachment( vk.screenMapWidth, vk.screenMapHeight, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            usage, &vk.screenMap.color_image, &vk.screenMap.color_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );

        // screenmap depth
        create_depth_attachment( vk.screenMapWidth, vk.screenMapHeight, (VkSampleCountFlagBits)vk.screenMapSamples,
            &vk.screenMap.depth_image, &vk.screenMap.depth_image_view, qtrue );
        
        // The shadow map. Made whether or not anything is casting a shadow yet:
        // a megabyte at the default size against a descriptor that would
        // otherwise point at nothing, and this renderer has already paid once
        // for an attachment that existed only when a cvar said so - see the
        // note beside the dynamic glow descriptors.
        if ( vk.shadowMapActive ) {
            create_shadow_attachment( vk.shadowMap.width, vk.shadowMap.height );
        }

        // refraction (PBR-60: full-res HDR copy in vk.color_format so clear
        // architectural glass preserves sharp distant geometry and HDR highlights,
        // while rough/frosted glass blurs cleanly down the mip chain).
        if ( vk.refractionActive )
		{
            uint32_t width = glConfig.vidWidth / REFRACTION_EXTRACT_SCALE;
            uint32_t height = glConfig.vidHeight / REFRACTION_EXTRACT_SCALE;
            uint32_t size = MAX( width, height );

            vk.refraction_extract_mips = 1;
            while ( ( size >> vk.refraction_extract_mips ) >= 1 && vk.refraction_extract_mips < REFRACTION_EXTRACT_MIPS )
                vk.refraction_extract_mips++;

            usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

            s_role = rg::FrameResourceRole::Refraction;
            create_color_attachment( width, height, VK_SAMPLE_COUNT_1_BIT, vk.color_format,
                usage, &vk.refraction_extract_image, &vk.refraction_extract_image_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0,
                vk.refraction_extract_mips );
            s_role = rg::FrameResourceRole::Persistent;
        }

        // MSAA
        if (vk.msaaActive) {
            create_color_attachment( glConfig.vidWidth, glConfig.vidHeight, (VkSampleCountFlagBits)vkSamples, vk.color_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                &vk.msaa_image, &vk.msaa_image_view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, qtrue, 0 );
        }

    // THE CAPTURE IMAGE, AND IT IS NOT ABOUT SUPERSAMPLING ANY MORE.
    usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    create_color_attachment( gls.captureWidth, gls.captureHeight, VK_SAMPLE_COUNT_1_BIT, vk.capture_format,
        usage, &vk.capture.image, &vk.capture.image_view , VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, qfalse, 0 );
#ifdef VK_PBR_BRDFLUT
    // BRDF LUT
    if( vk.cubemapActive ) {
        uint32_t size = 512;
        usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            
        create_color_attachment( size, size, VK_SAMPLE_COUNT_1_BIT, VK_FORMAT_R16G16_SFLOAT,
            usage, &vk.brdflut_image, &vk.brdflut_image_view , VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
    }
#endif

    // depth
    {
        // TRANSIENT and SAMPLED cannot both be asked for: transient says the
        // contents never leave the tile, and sampling is exactly the contents
        // leaving. Soft particles read it, so they take the flag away.
        // sceneDepthActive rather than sceneCopyActive: the sampled depth is
        // wanted by ambient occlusion as well, and it wants it without the
        // colour copy beside it.
        const qboolean hasStencil = vk_format_has_stencil( vk.depth_format );
        const qboolean copyDepth = ( vk.sceneDepthActive || hasStencil ) ? qtrue : qfalse;
        const qboolean transient = ( copyDepth || ( vk.fboActive && vk.bloomActive ) ) ? qfalse : qtrue;

        create_depth_attachment( glConfig.vidWidth, glConfig.vidHeight, (VkSampleCountFlagBits)vkSamples,
            &vk.depth_image, &vk.depth_image_view, transient, copyDepth );

        // One pixel when the feature is off. The descriptor on the uniform set
        // is written either way, because a descriptor a pipeline declares has
        // to point at something whether or not the shader ends up reading it.
        create_scene_depth_image(
            vk.sceneDepthActive ? glConfig.vidWidth : 1,
            vk.sceneDepthActive ? glConfig.vidHeight : 1,
            &vk.scene_depth_image, &vk.scene_depth_image_view );

        // Dedicated non-aliased allocation: bound permanently on uniform set
        // binding 8 so views without doCopy never inherit corrupted memory (C-02).
        s_role = rg::FrameResourceRole::Persistent;
        create_color_attachment(
            vk.sceneCopyActive ? glConfig.vidWidth : 1,
            vk.sceneCopyActive ? glConfig.vidHeight : 1,
            VK_SAMPLE_COUNT_1_BIT, vk.color_format,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            &vk.scene_color_image, &vk.scene_color_image_view,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, qfalse, 0 );
    }

    // Say how many, not just that it worked. A ceiling nobody can see is a
    // ceiling nobody notices approaching, and this one was reached by a
    // combination of two cvars that had never been switched on together.
    CL_RefPrintf( PRINT_ALL, "Vulkan: %i attachment(s), the pool holds %i\n",
        (int)num_attachments, (int)ARRAY_LEN( attachments ) );

    vk_alloc_attachment_memory();

    // A second view of the depth image, depth aspect only, so it can be read as
    // a texture. The attachment view above carries the stencil aspect whenever
    // the chosen format has one, and a view with two aspects is not a legal
    // sampled image - which is a validation error rather than a wrong picture,
    // so it would have been found, but only after the rest was written.
    if ( vk.sceneDepthActive )
    {
        VkImageViewCreateInfo view_desc;

        view_desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_desc.pNext = nullptr;
        view_desc.flags = 0;
        view_desc.image = vk.depth_image;
        view_desc.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_desc.format = vk.depth_format;
        view_desc.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        view_desc.subresourceRange.baseMipLevel = 0;
        view_desc.subresourceRange.levelCount = 1;
        view_desc.subresourceRange.baseArrayLayer = 0;
        view_desc.subresourceRange.layerCount = 1;

        VK_CHECK( vkCreateImageView( vk.device, &view_desc, nullptr, &vk.depth_sample_view ) );
        VK_SET_OBJECT_NAME( vk.depth_sample_view, "depth attachment - sampled view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    // MIG-07: Stencil-only sampled view of depth_image for Force Sight post-pass.
    if ( vk_format_has_stencil( vk.depth_format ) )
    {
        VkImageViewCreateInfo view_desc{};
        view_desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_desc.image = vk.depth_image;
        view_desc.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_desc.format = vk.depth_format;
        view_desc.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        view_desc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
        view_desc.subresourceRange.baseMipLevel = 0;
        view_desc.subresourceRange.levelCount = 1;
        view_desc.subresourceRange.baseArrayLayer = 0;
        view_desc.subresourceRange.layerCount = 1;

        VK_CHECK( vkCreateImageView( vk.device, &view_desc, nullptr, &vk.stencil_sample_view ) );
        VK_SET_OBJECT_NAME( vk.stencil_sample_view, "depth attachment - stencil sampled view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    VK_SET_OBJECT_NAME( vk.depth_image, "depth attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.depth_image_view, "depth attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.scene_depth_image, "scene depth copy", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.scene_depth_image_view, "scene depth copy", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.scene_color_image, "scene colour copy", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.scene_color_image_view, "scene colour copy", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.color_image, "color image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.color_image_view, "color image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.msaa_image, "color msaa image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.msaa_image_view, "color msaa view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.refraction_extract_image, "refraction extract attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.refraction_extract_image_view, "refraction extract attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    VK_SET_OBJECT_NAME( vk.capture.image, "capture image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.capture.image_view, "capture image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );

    if ( vk.dof.coc_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.dof.coc_image, "dof coc attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.dof.coc_image_view, "dof coc attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    if ( vk.dof.bokeh_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.dof.bokeh_image, "dof bokeh attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.dof.bokeh_image_view, "dof bokeh attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    if ( vk.smaa.edges_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.smaa.edges_image, "smaa edges attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.smaa.edges_image_view, "smaa edges attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    if ( vk.smaa.weights_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.smaa.weights_image, "smaa weights attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.smaa.weights_image_view, "smaa weights attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    if ( vk.godrays.raw_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.godrays.raw_image, "godrays raw attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.godrays.raw_image_view, "godrays raw attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }
    if ( vk.godrays.blur_image != VK_NULL_HANDLE ) {
        VK_SET_OBJECT_NAME( vk.godrays.blur_image, "godrays blur attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.godrays.blur_image_view, "godrays blur attachment", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    for ( i = 0; i < ARRAY_LEN(vk.bloom_image); i++ )
    {
        VK_SET_OBJECT_NAME( vk.bloom_image[i], va("bloom attachment %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
        VK_SET_OBJECT_NAME( vk.bloom_image_view[i], va("bloom attachment %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

#ifdef VK_PBR_BRDFLUT
    VK_SET_OBJECT_NAME( vk.brdflut_image, "brdf lut image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.brdflut_image_view, "brdf lut image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
#endif

    VK_SET_OBJECT_NAME( vk.cubeMap.color_image, "cubemap image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );

    for ( i = 0; i < ARRAY_LEN(vk.cubeMap.color_image_view); i++) {
        VK_SET_OBJECT_NAME( vk.cubeMap.color_image_view[i], va("cubemap image view %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
    }

    VK_SET_OBJECT_NAME( vk.cubeMap.depth_image, "cubemap depth image", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_EXT );
    VK_SET_OBJECT_NAME( vk.cubeMap.depth_image_view, "cubemap depth image view", VK_DEBUG_REPORT_OBJECT_TYPE_IMAGE_VIEW_EXT );
}

void vk_clear_depthstencil_attachments( qboolean clear_stencil ) {
    VkClearAttachment attachment;
    VkClearRect clear_rect[1];

    if ( !vk.active )
        return;

    if ( vk_world.dirty_depth_attachment == 0 )
        return;

    attachment.colorAttachment = 0;
    attachment.clearValue.depthStencil.depth = 0.0f;
    attachment.clearValue.depthStencil.stencil = 0;

    if ( clear_stencil && glConfig.stencilBits > 0 ) {
        attachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    else {
        attachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    }

    get_scissor_rect( &clear_rect[0].rect );
    clear_rect[0].baseArrayLayer = 0;
    clear_rect[0].layerCount = 1;

    vkCmdClearAttachments( vk.cmd->command_buffer, 1, &attachment, 1, clear_rect );
}

void vk_clear_color_attachments( const vec4_t color )
{
    VkClearAttachment attachment;
    VkClearRect clear_rect;
    
    if ( !vk.active )
        return;
  
    attachment.colorAttachment = 0;
    attachment.clearValue.color.float32[0] = color[0];
    attachment.clearValue.color.float32[1] = color[1];
    attachment.clearValue.color.float32[2] = color[2];
    attachment.clearValue.color.float32[3] = color[3];
    attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;

    get_scissor_rect( &clear_rect.rect );
    clear_rect.baseArrayLayer = 0;
    clear_rect.layerCount = 1;

    vkCmdClearAttachments( vk.cmd->command_buffer, 1, &attachment, 1, &clear_rect );
}

void vk_destroy_attachments( void )
{
    uint32_t i;

    // depth
    if (vk.scene_color_image) {
        vkDestroyImage(vk.device, vk.scene_color_image, nullptr);
        vkDestroyImageView(vk.device, vk.scene_color_image_view, nullptr);
        vk.scene_color_image = VK_NULL_HANDLE;
        vk.scene_color_image_view = VK_NULL_HANDLE;
    }

    if (vk.aoBlur.image) {
        vkDestroyImage(vk.device, vk.aoBlur.image, nullptr);
        vkDestroyImageView(vk.device, vk.aoBlur.image_view, nullptr);
        vk.aoBlur.image = VK_NULL_HANDLE;
        vk.aoBlur.image_view = VK_NULL_HANDLE;
    }

    if (vk.ao.image) {
        vkDestroyImage(vk.device, vk.ao.image, nullptr);
        vkDestroyImageView(vk.device, vk.ao.image_view, nullptr);
        vk.ao.image = VK_NULL_HANDLE;
        vk.ao.image_view = VK_NULL_HANDLE;
    }

    if (vk.tonemap.lum_image) {
        vkDestroyImage(vk.device, vk.tonemap.lum_image, nullptr);
        vkDestroyImageView(vk.device, vk.tonemap.lum_image_view, nullptr);
        vk.tonemap.lum_image = VK_NULL_HANDLE;
        vk.tonemap.lum_image_view = VK_NULL_HANDLE;
    }

    if (vk.tonemap.image) {
        vkDestroyImage(vk.device, vk.tonemap.image, nullptr);
        vkDestroyImageView(vk.device, vk.tonemap.image_view, nullptr);
        vk.tonemap.image = VK_NULL_HANDLE;
        vk.tonemap.image_view = VK_NULL_HANDLE;
    }

    if (vk.shadowMap.depth_image) {
        vkDestroyImage(vk.device, vk.shadowMap.depth_image, nullptr);
        vkDestroyImageView(vk.device, vk.shadowMap.depth_image_view, nullptr);
        vk.shadowMap.depth_image = VK_NULL_HANDLE;
        vk.shadowMap.depth_image_view = VK_NULL_HANDLE;
    }

    if (vk.scene_depth_image) {
        vkDestroyImage(vk.device, vk.scene_depth_image, nullptr);
        vkDestroyImageView(vk.device, vk.scene_depth_image_view, nullptr);
        vk.scene_depth_image = VK_NULL_HANDLE;
        vk.scene_depth_image_view = VK_NULL_HANDLE;
    }

    if (vk.depth_sample_view) {
        vkDestroyImageView(vk.device, vk.depth_sample_view, nullptr);
        vk.depth_sample_view = VK_NULL_HANDLE;
    }

    if (vk.stencil_sample_view) {
        vkDestroyImageView(vk.device, vk.stencil_sample_view, nullptr);
        vk.stencil_sample_view = VK_NULL_HANDLE;
    }

    if (vk.depth_image) {
        vkDestroyImage(vk.device, vk.depth_image, nullptr);
        vkDestroyImageView(vk.device, vk.depth_image_view, nullptr);
        vk.depth_image = VK_NULL_HANDLE;
        vk.depth_image_view = VK_NULL_HANDLE;
    }

    // MSAA
    if (vk.msaa_image) {
        vkDestroyImage(vk.device, vk.msaa_image, nullptr);
        vkDestroyImageView(vk.device, vk.msaa_image_view, nullptr);
        vk.msaa_image = VK_NULL_HANDLE;
        vk.msaa_image_view = VK_NULL_HANDLE;
    }

    // color
    if (vk.color_image) {
        vkDestroyImage(vk.device, vk.color_image, nullptr);
        vkDestroyImageView(vk.device, vk.color_image_view, nullptr);
        vk.color_image = VK_NULL_HANDLE;
        vk.color_image_view = VK_NULL_HANDLE;
    }

    // color copy
    if (vk.refraction_extract_image) {
        vkDestroyImage(vk.device, vk.refraction_extract_image, nullptr);
        vkDestroyImageView(vk.device, vk.refraction_extract_image_view, nullptr);
        vk.refraction_extract_image = VK_NULL_HANDLE;
        vk.refraction_extract_image_view = VK_NULL_HANDLE;
    }

    // dof (FX-03)
    if ( vk.dof.coc_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.dof.coc_image, nullptr );
        vkDestroyImageView( vk.device, vk.dof.coc_image_view, nullptr );
        vk.dof.coc_image = VK_NULL_HANDLE;
        vk.dof.coc_image_view = VK_NULL_HANDLE;
    }
    if ( vk.dof.bokeh_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.dof.bokeh_image, nullptr );
        vkDestroyImageView( vk.device, vk.dof.bokeh_image_view, nullptr );
        vk.dof.bokeh_image = VK_NULL_HANDLE;
        vk.dof.bokeh_image_view = VK_NULL_HANDLE;
    }
    vk.dofActive = qfalse;

    // smaa (FX-06)
    if ( vk.smaa.edges_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.smaa.edges_image, nullptr );
        vkDestroyImageView( vk.device, vk.smaa.edges_image_view, nullptr );
        vk.smaa.edges_image = VK_NULL_HANDLE;
        vk.smaa.edges_image_view = VK_NULL_HANDLE;
    }
    if ( vk.smaa.weights_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.smaa.weights_image, nullptr );
        vkDestroyImageView( vk.device, vk.smaa.weights_image_view, nullptr );
        vk.smaa.weights_image = VK_NULL_HANDLE;
        vk.smaa.weights_image_view = VK_NULL_HANDLE;
    }
    vk.smaaActive = qfalse;

    // godrays (VOL-27)
    if ( vk.godrays.raw_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.raw_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.raw_image_view, nullptr );
        vk.godrays.raw_image = VK_NULL_HANDLE;
        vk.godrays.raw_image_view = VK_NULL_HANDLE;
    }
    if ( vk.godrays.blur_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.godrays.blur_image, nullptr );
        vkDestroyImageView( vk.device, vk.godrays.blur_image_view, nullptr );
        vk.godrays.blur_image = VK_NULL_HANDLE;
        vk.godrays.blur_image_view = VK_NULL_HANDLE;
    }
    vk.godraysActive = qfalse;

    // bloom
    if (vk.bloom_image[0]) {
        for (i = 0; i < ARRAY_LEN(vk.bloom_image); i++) {
            vkDestroyImage(vk.device, vk.bloom_image[i], nullptr);
            vkDestroyImageView(vk.device, vk.bloom_image_view[i], nullptr);
            vk.bloom_image[i] = VK_NULL_HANDLE;
            vk.bloom_image_view[i] = VK_NULL_HANDLE;
        }
    }

    // backdrop blur (UI-69)
    for ( i = 0; i < ARRAY_LEN( vk.backdropBlur.image ); i++ ) {
        if ( vk.backdropBlur.image[i] != VK_NULL_HANDLE ) {
            vkDestroyImage( vk.device, vk.backdropBlur.image[i], nullptr );
            vkDestroyImageView( vk.device, vk.backdropBlur.image_view[i], nullptr );
            vk.backdropBlur.image[i] = VK_NULL_HANDLE;
            vk.backdropBlur.image_view[i] = VK_NULL_HANDLE;
        }
    }
    vk.backdropBlur.level_count = 0;
    vk.backdropBlur.captured = qfalse;

    // PRF-04: FSR 1.0 EASU intermediate target
    if ( vk.upscale.easu_image != VK_NULL_HANDLE ) {
        vkDestroyImage( vk.device, vk.upscale.easu_image, nullptr );
        vkDestroyImageView( vk.device, vk.upscale.easu_image_view, nullptr );
        vk.upscale.easu_image = VK_NULL_HANDLE;
        vk.upscale.easu_image_view = VK_NULL_HANDLE;
    }
    vk.upscale.width = 0;
    vk.upscale.height = 0;
    vk.upscaleActive = qfalse;

    // screenmap
    if (vk.screenMap.color_image) {
        vkDestroyImage(vk.device, vk.screenMap.color_image, nullptr);
        vkDestroyImageView(vk.device, vk.screenMap.color_image_view, nullptr);
        vk.screenMap.color_image = VK_NULL_HANDLE;
        vk.screenMap.color_image_view = VK_NULL_HANDLE;
    }

    if (vk.screenMap.color_image_msaa) {
        vkDestroyImage(vk.device, vk.screenMap.color_image_msaa, nullptr);
        vkDestroyImageView(vk.device, vk.screenMap.color_image_view_msaa, nullptr);
        vk.screenMap.color_image_msaa = VK_NULL_HANDLE;
        vk.screenMap.color_image_view_msaa = VK_NULL_HANDLE;
    }

    if (vk.screenMap.depth_image) {
        vkDestroyImage(vk.device, vk.screenMap.depth_image, nullptr);
        vkDestroyImageView(vk.device, vk.screenMap.depth_image_view, nullptr);
        vk.screenMap.depth_image = VK_NULL_HANDLE;
        vk.screenMap.depth_image_view = VK_NULL_HANDLE;
    }

    if (vk.capture.image) {
        vkDestroyImage(vk.device, vk.capture.image, nullptr);
        vkDestroyImageView(vk.device, vk.capture.image_view, nullptr);
        vk.capture.image = VK_NULL_HANDLE;
        vk.capture.image_view = VK_NULL_HANDLE;
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.brdflut_image_view ) {
        vkDestroyImage(vk.device, vk.brdflut_image, nullptr);
        vkDestroyImageView(vk.device, vk.brdflut_image_view, nullptr);
        vk.brdflut_image = VK_NULL_HANDLE;
        vk.brdflut_image_view = VK_NULL_HANDLE;
    }
#endif

    // render world to cubemap
    if ( vk.cubeMap.color_image ) {
        vkDestroyImage(vk.device, vk.cubeMap.color_image, nullptr);
        vk.cubeMap.color_image = VK_NULL_HANDLE;
    }
    
    for ( i = 0; i < ARRAY_LEN(vk.cubeMap.color_image_view); i++) {      
        vkDestroyImageView(vk.device, vk.cubeMap.color_image_view[i], nullptr);
        vk.cubeMap.color_image_view[i] = VK_NULL_HANDLE;
    }

    if ( vk.cubeMap.depth_image ) {
        vkDestroyImage(vk.device, vk.cubeMap.depth_image, nullptr);
        // cubeMap's own view. This said vk.depth_image_view, which is destroyed
        // at the top of this function, so the cubemap's view leaked every time.
        vkDestroyImageView(vk.device, vk.cubeMap.depth_image_view, nullptr);
        vk.cubeMap.depth_image = VK_NULL_HANDLE;
        vk.cubeMap.depth_image_view = VK_NULL_HANDLE;
    }
	
    // image memory
    for (i = 0; i < vk.image_memory_count; i++) {
        vk_free_image_memory(&vk.image_memory[i]);
    }

    vk.image_memory_count = 0;
}