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
#include "vk_pipeline_key.h"
#include "core/jobs.h"

#include <vector>

static_assert( GLS_SRCBLEND_BITS == df3::vk_pipe::kGlsSrcBlendBits, "GLS_SRCBLEND_BITS mismatch" );
static_assert( GLS_SRCBLEND_ONE == df3::vk_pipe::kGlsSrcBlendOne, "GLS_SRCBLEND_ONE mismatch" );
static_assert( GLS_SRCBLEND_SRC_ALPHA == df3::vk_pipe::kGlsSrcBlendSrcAlpha, "GLS_SRCBLEND_SRC_ALPHA mismatch" );
static_assert( GLS_DSTBLEND_BITS == df3::vk_pipe::kGlsDstBlendBits, "GLS_DSTBLEND_BITS mismatch" );
static_assert( GLS_DSTBLEND_ONE == df3::vk_pipe::kGlsDstBlendOne, "GLS_DSTBLEND_ONE mismatch" );
static_assert( GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA == df3::vk_pipe::kGlsDstBlendOneMinusSrcAlpha, "GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA mismatch" );
static_assert( GLS_DEPTHMASK_TRUE == df3::vk_pipe::kGlsDepthMaskTrue, "GLS_DEPTHMASK_TRUE mismatch" );
static_assert( GLS_DEPTHTEST_DISABLE == df3::vk_pipe::kGlsDepthTestDisable, "GLS_DEPTHTEST_DISABLE mismatch" );
static_assert( GLS_DEPTHFUNC_EQUAL == df3::vk_pipe::kGlsDepthFuncEqual, "GLS_DEPTHFUNC_EQUAL mismatch" );

static df3::vk_pipe::KeyFields vk_def_to_key_fields( const Vk_Pipeline_Def *def ) {
    df3::vk_pipe::KeyFields f;
    f.stateBits          = def->state_bits;
    f.faceCulling        = static_cast<uint32_t>( def->face_culling );
    f.polygonOffset      = def->polygon_offset ? 1u : 0u;
    f.mirror             = def->mirror ? 1u : 0u;
    f.vboSkinned         = def->vbo_ghoul2 ? 1u : 0u;
    f.vboStatic          = def->vbo_mdv ? 1u : 0u;
    f.vboInstanced       = def->vbo_instanced ? 1u : 0u;
    f.vboDfwEval         = def->vbo_dfw_eval ? 1u : 0u;
    f.depthOnly          = def->depth_only ? 1u : 0u;
    f.shaderType         = static_cast<uint32_t>( def->shader_type );
    f.primitives         = static_cast<uint32_t>( def->primitives );
    f.surfaceSpriteFlags = def->surface_sprite_flags;
    f.fogMode            = static_cast<uint32_t>( def->fog_mode );
    f.fogStage           = static_cast<uint32_t>( def->fog_stage );
    f.lineWidth          = static_cast<uint32_t>( def->line_width );
    f.absLight           = def->abs_light ? 1u : 0u;
    f.allowDiscard       = def->allow_discard ? 1u : 0u;
    f.stencilRef         = static_cast<uint32_t>( def->stencil_ref );
    f.lightFlags         = static_cast<uint32_t>( def->vk_light_flags );
#ifdef USE_VK_PBR
    f.pbrFlags           = def->vk_pbr_flags;
#endif
    return f;
}

static VkPipelineLayout vk_pipeline_layout_for_def( const Vk_Pipeline_Def *def );


#define ALLOC_SPEC_ENTRY( arr, index, struct_type, struct_data, member ) \
    arr[index].constantID = (index); \
    arr[index].offset = offsetof(struct_type, member); \
    arr[index].size = sizeof(struct_data.member);

#define INIT_SPEC_ENTRY_VERT( index, member ) \
    ALLOC_SPEC_ENTRY( vert_spec_entries, index, struct VertSpecData, vert_spec_data, member )

#define INIT_SPEC_ENTRY_FRAG( index, member ) \
    ALLOC_SPEC_ENTRY( frag_spec_entries, index, struct FragSpecData, frag_spec_data, member )

// SHD-17: Stack-local vertex input builder (replaces file-scope static arrays
// so graphics pipeline compilation is re-entrant and thread-safe for df3Jobs).
struct VkVertexInputBuilder {
#ifdef USE_VK_PBR
    VkVertexInputBindingDescription   bindings[14];
    VkVertexInputAttributeDescription attribs[9];
#else
    VkVertexInputBindingDescription   bindings[10];
    VkVertexInputAttributeDescription attribs[8];
#endif
    uint32_t num_binds = 0;
    uint32_t num_attrs = 0;
#ifdef USE_VBO
    qboolean is_ghoul2_vbo = qfalse;
    qboolean is_mdv_vbo = qfalse;
    qboolean is_dfw_eval_vbo = qfalse;
#endif

    uint32_t bind_stride( uint32_t in ) const noexcept {
#ifdef USE_VBO
        if ( is_ghoul2_vbo )
            return static_cast<uint32_t>( get_mdxm_stride() );
        else if ( is_mdv_vbo )
            return static_cast<uint32_t>( get_mdv_stride() );
#endif
        return in;
    }

    void push_bind_instance( uint32_t binding, uint32_t stride ) noexcept {
#ifdef USE_VBO
        if ( ( is_ghoul2_vbo || is_mdv_vbo || is_dfw_eval_vbo ) && ( binding == 1 || binding == 6 || binding == 7 ) )
            return;
#endif
        bindings[num_binds].binding = binding;
        bindings[num_binds].stride = bind_stride( stride );
        bindings[num_binds].inputRate = VK_VERTEX_INPUT_RATE_INSTANCE;
        num_binds++;
    }

    void push_bind( uint32_t binding, uint32_t stride ) noexcept {
#ifdef USE_VBO
        if ( ( is_ghoul2_vbo || is_mdv_vbo || is_dfw_eval_vbo ) && ( binding == 1 || binding == 6 || binding == 7 ) )
            return;
#endif
        bindings[num_binds].binding = binding;
        bindings[num_binds].stride = bind_stride( stride );
        bindings[num_binds].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        num_binds++;
    }

    void push_attr( uint32_t location, uint32_t binding, VkFormat format ) noexcept {
#ifdef USE_VBO
        if ( ( is_ghoul2_vbo || is_mdv_vbo || is_dfw_eval_vbo ) && ( binding == 1 || binding == 6 || binding == 7 ) )
            return;
#endif
        attribs[num_attrs].location = location;
        attribs[num_attrs].binding = binding;
        attribs[num_attrs].format = format;
        attribs[num_attrs].offset = 0;
        num_attrs++;
    }
};

static void vk_push_layout_binding( VkDescriptorSetLayoutBinding *bind, VkDescriptorType type,
    uint32_t binding,VkShaderStageFlags flags ) 
{
    bind[binding].binding = binding;
    bind[binding].descriptorType = type;
    bind[binding].descriptorCount = 1;
    bind[binding].stageFlags = flags;
    bind[binding].pImmutableSamplers = nullptr;
}

static void vk_create_layout_binding( int binding, VkDescriptorType type, 
    VkShaderStageFlags flags, VkDescriptorSetLayout *layout, qboolean is_uniform ) 
{
    uint32_t count = 1;
    VkDescriptorSetLayoutBinding bind[VK_DESC_UNIFORM_BINDING_COUNT];
    VkDescriptorSetLayoutCreateInfo desc;
    
    vk_push_layout_binding( bind, type, binding, flags );

    if ( is_uniform ) {
        const VkShaderStageFlags uniform_flags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        vk_push_layout_binding( bind, type, VK_DESC_UNIFORM_CAMERA_BINDING, uniform_flags );
        // PBR-59: light list + 256-bit cluster masks live in a dynamic SSBO (> 16 KiB UBO ceiling).
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, VK_DESC_UNIFORM_LIGHT_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, type, VK_DESC_UNIFORM_ENTITY_BINDING, uniform_flags );
        vk_push_layout_binding( bind, type, VK_DESC_UNIFORM_BONES_BINDING, VK_SHADER_STAGE_VERTEX_BIT );
        vk_push_layout_binding( bind, type, VK_DESC_UNIFORM_FOGS_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, type, VK_DESC_UNIFORM_GLOBAL_BINDING, uniform_flags );

        // Not dynamic uniform buffers like the six above them, so they are
        // pushed with their own type and left out of VK_DESC_UNIFORM_COUNT.
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_SCENE_DEPTH_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_SCENE_COLOR_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_SKY_CUBE_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_SHADOW_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_AO_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            VK_DESC_UNIFORM_INSTANCES_BINDING, VK_SHADER_STAGE_VERTEX_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            VK_DESC_UNIFORM_FX_INSTANCES_BINDING, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            VK_DESC_UNIFORM_MORPH_BINDING, VK_SHADER_STAGE_VERTEX_BIT );
        vk_push_layout_binding( bind, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            VK_DESC_UNIFORM_LIGHT_VOLUME_BINDING, VK_SHADER_STAGE_FRAGMENT_BIT );

        count = VK_DESC_UNIFORM_BINDING_COUNT;
    }

    desc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = 0;
    desc.bindingCount = count;
    desc.pBindings = bind;
    VK_CHECK(vkCreateDescriptorSetLayout(vk.device, &desc, nullptr, layout));
}

void vk_create_descriptor_layout( void )
{
    vk_debug("Create: vk.descriptor_pool, vk.set_layout, vk.pipeline_layout\n");

    // Like command buffers, descriptor sets are allocated from a pool. 
    // So we must first create the Descriptor pool.
    {
        VkDescriptorPoolSize pool_size[4];
        VkDescriptorPoolCreateInfo desc;
        uint32_t i, maxSets;

        pool_size[0].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        pool_size[0].descriptorCount = MAX_DRAWIMAGES + 1 + 1 + 1 + ( VK_NUM_BLUR_PASSES * 4 ) + 1 + 1 + 2 + 2 + 1; // +1 MIG-07, +2 FX-06, +2 VOL-27, +1 PRF-04

        // The scene-depth, scene-colour, sky-cube, shadow, AO and light-volume
        // bindings live on the uniform set (VK_DESC_UNIFORM_SAMPLER_COUNT = 6);
        // bindings 12..14 are non-dynamic storage buffers counted in pool_size[3].
        pool_size[0].descriptorCount +=
            NUM_COMMAND_BUFFERS * VK_DESC_UNIFORM_SAMPLER_COUNT;

        pool_size[0].descriptorCount += 1 + ( MAX_DRAWIMAGES * 2 ); // + 1:  brdf-lut | MAX_DRAWIMAGES * (physical + normal)

        pool_size[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        pool_size[1].descriptorCount = ( VK_DESC_UNIFORM_COUNT - 1 ) * NUM_COMMAND_BUFFERS;

        pool_size[2].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
        pool_size[2].descriptorCount = NUM_COMMAND_BUFFERS;
#ifdef USE_VBO_SS
        pool_size[2].descriptorCount += (MAX_SUB_BSP + 1);
#endif

        pool_size[3].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        pool_size[3].descriptorCount = NUM_COMMAND_BUFFERS * 3;

        for (i = 0, maxSets = 0; i < ARRAY_LEN(pool_size); i++) {
            maxSets += pool_size[i].descriptorCount;
        }

        desc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        desc.pNext = nullptr;
        //desc.flags = 0; // used by the cinematic images
        desc.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT; // used by the cinematic images
        desc.maxSets = maxSets;
        desc.poolSizeCount = ARRAY_LEN(pool_size);
        desc.pPoolSizes = pool_size;
        VK_CHECK(vkCreateDescriptorPool(vk.device, &desc, nullptr, &vk.descriptor_pool));
    }

    // Growable per-image sampler descriptor pool chain (FND-77):
    // pools are allocated in chunks of kVkImageDescPoolChunkSets on demand.
    Com_Memset( vk.image_descriptor_pools, 0, sizeof( vk.image_descriptor_pools ) );
    vk.image_descriptor_pool_count = 0;
    vk.image_descriptor_pool_active = 0;

    // Descriptor set layout
    {
        vk_create_layout_binding( 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT, &vk.set_layout_sampler, qfalse );
        vk_create_layout_binding( 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT, &vk.set_layout_uniform, qtrue );
        vk_create_layout_binding( 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_VERTEX_BIT, &vk.set_layout_storage, qfalse );

#ifdef USE_VK_PBR
        // The five physically-based textures in one set, with a binding each,
        // and marked as a PUSH descriptor set: nothing is ever allocated from a
        // pool for it. The images are written straight into the command buffer
        // at draw time, which is what makes one set possible at all - four of
        // the five belong to the material and the fifth changes per surface, so
        // a set holding all five could not be cached on either.
        if ( vk.pushDescriptorAvailable ) {
            VkDescriptorSetLayoutBinding    bind[VK_DESC_PBR_BINDING_COUNT];
            VkDescriptorSetLayoutCreateInfo desc;
            uint32_t                        i;

            for ( i = 0; i < VK_DESC_PBR_BINDING_COUNT; i++ ) {
                bind[i].binding = i;
                bind[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                bind[i].descriptorCount = 1;
                bind[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
                bind[i].pImmutableSamplers = nullptr;
            }

            desc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
            desc.pNext = nullptr;
            desc.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
            desc.bindingCount = VK_DESC_PBR_BINDING_COUNT;
            desc.pBindings = bind;
            VK_CHECK( vkCreateDescriptorSetLayout( vk.device, &desc, nullptr, &vk.set_layout_pbr ) );
        }
#endif
    }
}

void vk_create_pipeline_layout( void )
{
    // Pipeline layouts
    VkDescriptorSetLayout set_layouts[VK_DESC_COUNT];
    VkPipelineLayoutCreateInfo desc;
    VkPushConstantRange push_range;
    
    push_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push_range.offset = 0;
    push_range.size = sizeof( pushConst ); // was a literal 64, which the struct outgrew

    // Main pipeline layout
    set_layouts[0] = vk.set_layout_uniform; // fog/dlight parameters
    set_layouts[1] = vk.set_layout_sampler; // diffuse
    set_layouts[2] = vk.set_layout_sampler; // lightmap / fog-only
    set_layouts[3] = vk.set_layout_sampler; // blend
    set_layouts[4] = vk.set_layout_sampler; // collapsed fog texture
#ifdef USE_VK_PBR
    // brdfLUT, normalMap, physicalMap, prefiltered envmap and deluxeMap, all in
    // this one, one binding each.
    set_layouts[VK_DESC_PBR] = vk.set_layout_pbr;
#endif

    desc.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = 0;
    desc.setLayoutCount = vk.descriptorSetCount;
    desc.pSetLayouts = set_layouts;
    desc.pushConstantRangeCount = 1;
    desc.pPushConstantRanges = &push_range;
    VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout));
    VK_SET_OBJECT_NAME(vk.pipeline_layout, "pipeline layout - main", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);

#ifdef USE_VBO_SS
    // surface sprites ssbo
    set_layouts[1] = vk.set_layout_storage; 
    VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout_surface_sprite));
    VK_SET_OBJECT_NAME(vk.pipeline_layout_surface_sprite, "pipeline layout - surface sprites", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);
#endif

    // post-processing pipeline
    set_layouts[0] = vk.set_layout_sampler; // sampler
    set_layouts[1] = vk.set_layout_sampler; // sampler
    set_layouts[2] = vk.set_layout_sampler; // sampler
    set_layouts[3] = vk.set_layout_sampler; // sampler

    desc.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    desc.pNext = nullptr;
    desc.flags = 0;
    desc.setLayoutCount = 1;
    desc.pSetLayouts = set_layouts;
    // Two floats: one for the tone curve's exposure, and the shadow map debug
    // view's near and far planes sharing the same bytes.
    VkPushConstantRange post_range;
    post_range.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    post_range.offset = 0;
    // 128 bytes (Vulkan guaranteed maxPushConstantsSize floor) so post-passes
    // (underwater LiquidParams 64B, motion-blur matrix 80B, godrays, tonemap)
    // share one layout without per-pass UBO churn.
    post_range.size = 128;

    desc.pushConstantRangeCount = 1;
    desc.pPushConstantRanges = &post_range;
    VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout_post_process));

    desc.setLayoutCount = VK_NUM_BLUR_PASSES;

    VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout_blend));

    VK_SET_OBJECT_NAME(vk.pipeline_layout_post_process, "pipeline layout - post-processing", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);
    VK_SET_OBJECT_NAME(vk.pipeline_layout_blend, "pipeline layout - blend", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);

    // VOL-27 / P4-3 / P5-9 (ENG-36 / ENG-53): set 0 = uniform (light SSBO, fogs UBO, scene_depth, shadow_atlas),
    // set 1 = blue noise 2D sampler, set 2 = 3D lightGrid sampler (empty3d fallback),
    // set 3 = sky cubemap sampler (prefiltered sky IBL or skyCubeImage, emptyCubemap fallback), 128B frag push.
    {
        VkDescriptorSetLayout godrays_layouts[4] = {
            vk.set_layout_uniform,
            vk.set_layout_sampler,
            vk.set_layout_sampler,
            vk.set_layout_sampler
        };
        desc.setLayoutCount = 4;
        desc.pSetLayouts = godrays_layouts;
        VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout_godrays));
        VK_SET_OBJECT_NAME(vk.pipeline_layout_godrays, "pipeline layout - godrays", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);
        desc.pSetLayouts = set_layouts;
    }

#ifdef VK_PBR_BRDFLUT
    if( vk.cubemapActive ) {
        desc.setLayoutCount = 1;

        VK_CHECK(vkCreatePipelineLayout(vk.device, &desc, nullptr, &vk.pipeline_layout_brdflut));
        VK_SET_OBJECT_NAME(vk.pipeline_layout_brdflut, "pipeline layout - brdflut", VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_LAYOUT_EXT);
    }
#endif

}

// Applications specify vertex input attribute and vertex input binding
// descriptions as part of graphics pipeline creation
// A vertex binding describes at which rate to load data
// from memory throughout the vertices
static bool vk_push_vertex_input_binding_attribute( const Vk_Pipeline_Def *def, VkVertexInputBuilder *vi, const char **outErr ) noexcept {
    vi->num_binds = vi->num_attrs = 0; // reset

#ifdef USE_VBO
    vi->is_ghoul2_vbo = def->vbo_ghoul2;
    vi->is_mdv_vbo = def->vbo_mdv;
    vi->is_dfw_eval_vbo = ( def->shader_type == TYPE_LIQUID ) ? qfalse : def->vbo_dfw_eval;
#endif

#ifdef USE_VBO_SS
    if ( def->surface_sprite_flags )
    {
        // THE QUAD MESH IS NOT READ.

        // instance
        const uint32_t stride = static_cast<uint32_t>( sizeof( sprite_t ) );
        vi->push_bind_instance( 1, stride );                         // xyz array
        vi->push_bind_instance( 2, stride );                         // normal
        vi->push_bind_instance( 3, stride );                         // color
        vi->push_bind_instance( 4, stride );                         // width height
        vi->push_bind_instance( 5, stride );                         // skew
        vi->push_attr( 1, 1, VK_FORMAT_R32G32B32A32_SFLOAT );
        vi->push_attr( 2, 2, VK_FORMAT_R32G32B32A32_SFLOAT );
        vi->push_attr( 3, 3, VK_FORMAT_R8G8B8A8_UNORM );
        vi->push_attr( 4, 4, VK_FORMAT_R32G32_SFLOAT );
        vi->push_attr( 5, 5, VK_FORMAT_R32G32_SFLOAT );
        return true;
    }
#endif
    switch ( def->shader_type ) {
        case TYPE_FOG_ONLY:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            break;

        case TYPE_COLOR_WHITE:
        case TYPE_COLOR_GREEN:
        case TYPE_COLOR_RED:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            break;

        case TYPE_REFRACTION:
        case TYPE_LIQUID:
        case TYPE_FLARE:
        case TYPE_VOLUMETRIC_CONE:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 1, sizeof( color4ub_t ) );				// color array
            vi->push_bind( 2, sizeof( vec2_t ) );					// st0 array
            vi->push_bind( 5, sizeof( vec4_t ) );					// normals
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 1, 1, VK_FORMAT_R8G8B8A8_UNORM );
            vi->push_attr( 2, 2, VK_FORMAT_R32G32_SFLOAT );
            vi->push_attr( 5, 5, VK_FORMAT_R32G32B32A32_SFLOAT );
            break;

        // Position and a direction. No colour and no texture coordinates: the
        // cube is sampled by the direction, and the sky has no vertex colour.
        case TYPE_SKYCUBE:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 5, sizeof( vec4_t ) );					// direction, in the normal slot
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 5, 5, VK_FORMAT_R32G32B32A32_SFLOAT );
            break;

        case TYPE_SKY_FULLSCREEN:
        case TYPE_SKY_HORIZON:
        case TYPE_SKY_ORBITAL:
        case TYPE_FX_PARTICLE:
            // Vertex-less draw generated from gl_VertexIndex (and gl_InstanceIndex for FX): no vertex buffers.
            break;

        case TYPE_SINGLE_TEXTURE_IDENTITY:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 2, sizeof( vec2_t ) );					// st0 array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 2, 2, VK_FORMAT_R32G32_SFLOAT );
            break;

        case TYPE_SINGLE_TEXTURE:
        case TYPE_SINGLE_TEXTURE_DF:
        case TYPE_SINGLE_TEXTURE_MSDF:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 1, sizeof( color4ub_t ) );				// color array
            vi->push_bind( 2, sizeof( vec2_t ) );					// st0 array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 1, 1, VK_FORMAT_R8G8B8A8_UNORM );
            vi->push_attr( 2, 2, VK_FORMAT_R32G32_SFLOAT );
            break;

        case TYPE_MULTI_TEXTURE_MUL2:
        case TYPE_MULTI_TEXTURE_ADD2_IDENTITY:
        case TYPE_MULTI_TEXTURE_ADD2:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 1, sizeof( color4ub_t ) );				// color array
            vi->push_bind( 2, sizeof( vec2_t ) );					// st0 array
            vi->push_bind( 3, sizeof( vec2_t ) );					// st1 array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 1, 1, VK_FORMAT_R8G8B8A8_UNORM );
            vi->push_attr( 2, 2, VK_FORMAT_R32G32_SFLOAT );
            vi->push_attr( 3, 3, VK_FORMAT_R32G32_SFLOAT );
            break;

        case TYPE_BLEND2_ADD:
        case TYPE_BLEND2_MUL:
        case TYPE_BLEND2_ALPHA:
        case TYPE_BLEND2_ONE_MINUS_ALPHA:
        case TYPE_BLEND2_MIX_ALPHA:
        case TYPE_BLEND2_MIX_ONE_MINUS_ALPHA:
        case TYPE_BLEND2_DST_COLOR_SRC_ALPHA:
            vi->push_bind( 0, sizeof( vec4_t ) );					// xyz array
            vi->push_bind( 1, sizeof( color4ub_t ) );				// color0 array
            vi->push_bind( 2, sizeof( vec2_t ) );					// st0 array
            vi->push_bind( 3, sizeof( vec2_t ) );					// st1 array
            vi->push_bind( 6, sizeof( color4ub_t ) );				// color1 array
            vi->push_attr( 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT );
            vi->push_attr( 1, 1, VK_FORMAT_R8G8B8A8_UNORM );
            vi->push_attr( 2, 2, VK_FORMAT_R32G32_SFLOAT );
            vi->push_attr( 3, 3, VK_FORMAT_R32G32_SFLOAT );
            vi->push_attr( 6, 6, VK_FORMAT_R8G8B8A8_UNORM );
            break;

        default:
            if ( outErr ) *outErr = "vk_push_vertex_input_binding_attribute: invalid shader type";
            return false;
    }

 #ifdef USE_VK_PBR
    if ( def->vk_light_flags )
    {
        vi->push_bind( 8, sizeof(vec4_t) );                          // qtangent
        vi->push_attr( 8, 8, VK_FORMAT_R32G32B32A32_SFLOAT );

        if ( !(def->vk_light_flags & LIGHTDEF_USE_LIGHT_VECTOR) )
        {
            vi->push_bind( 9, sizeof(vec4_t) );                      // lightdir
            vi->push_attr( 9, 9, VK_FORMAT_R32G32B32A32_SFLOAT );
        }
    }
#endif

    if ( ( def->shader_type == TYPE_FOG_ONLY || def->shader_type == TYPE_REFRACTION
            || def->shader_type == TYPE_LIQUID ) ||
            ( def->shader_type >= TYPE_GENERIC_BEGIN && def->shader_type <= TYPE_GENERIC_END ) )
    {
        // bind attributes for fog and generic gpu shading shaders
        switch ( def->shader_type ) {
            case TYPE_REFRACTION:
            case TYPE_LIQUID:
            case TYPE_FOG_ONLY:
                break;
            default:
                if ( def->vk_light_flags || def->vbo_ghoul2 || def->vbo_mdv || def->vbo_dfw_eval )
                {
                    vi->push_bind( 5, sizeof( vec4_t ) );    // normals
                    vi->push_attr( 5, 5, VK_FORMAT_R32G32B32A32_SFLOAT );
                }
                break;
        }

        if ( def->vbo_ghoul2 )
        {
            vi->push_bind( 10, sizeof( vec4_t ) );		// bone indexes
            vi->push_attr( 10, 10, VK_FORMAT_R8G8B8A8_UINT );

            vi->push_bind( 11, sizeof( vec4_t ) );		// bone weights
            vi->push_attr( 11, 11, VK_FORMAT_R8G8B8A8_UNORM );
        }
    }
    return true;
}

static bool vk_set_pipeline_color_blend_attachment_factor( const Vk_Pipeline_Def *def,
    VkPipelineColorBlendAttachmentState *attachment_blend_state, const char **outErr ) noexcept
{
    // source
    switch (def->state_bits & GLS_SRCBLEND_BITS)
    {
        case GLS_SRCBLEND_ZERO:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
            break;
        case GLS_SRCBLEND_ONE:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            break;
        case GLS_SRCBLEND_DST_COLOR:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
            break;
        case GLS_SRCBLEND_ONE_MINUS_DST_COLOR:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
            break;
        case GLS_SRCBLEND_SRC_ALPHA:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            break;
        case GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            break;
        case GLS_SRCBLEND_DST_ALPHA:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
            break;
        case GLS_SRCBLEND_ONE_MINUS_DST_ALPHA:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
            break;
        case GLS_SRCBLEND_ALPHA_SATURATE:
            attachment_blend_state->srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
            break;
        default:
            break;
    }

    // destination
    switch (def->state_bits & GLS_DSTBLEND_BITS)
    {
        case GLS_DSTBLEND_ZERO:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
            break;
        case GLS_DSTBLEND_ONE:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            break;
        case GLS_DSTBLEND_SRC_COLOR:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
            break;
        case GLS_DSTBLEND_ONE_MINUS_SRC_COLOR:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
            break;
        case GLS_DSTBLEND_SRC_ALPHA:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            break;
        case GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            break;
        case GLS_DSTBLEND_DST_ALPHA:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_DST_ALPHA;
            break;
        case GLS_DSTBLEND_ONE_MINUS_DST_ALPHA:
            attachment_blend_state->dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
            break;
        default:
            if ( outErr ) *outErr = "create_pipeline: invalid dst blend state bits";
            return false;
    }
    return true;
}

static void set_shader_stage_desc( VkPipelineShaderStageCreateInfo *desc, VkShaderStageFlagBits stage, VkShaderModule shader_module, const char *entry ) noexcept {
    desc->sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    desc->pNext = nullptr;
    desc->flags = 0;
    desc->stage = stage;
    desc->module = shader_module;
    desc->pName = entry;
    desc->pSpecializationInfo = nullptr;
}

// fill_rasterization_state
static bool fill_rasterization_state( const Vk_Pipeline_Def *def, renderPass_t renderPassIndex,
    VkPipelineRasterizationStateCreateInfo *rasterization_state_out, const char **outErr ) noexcept
{
    VkPipelineRasterizationStateCreateInfo &rasterization_state = *rasterization_state_out;

    // Rasterization.
    // The rasterizer takes the geometry that is shaped by the vertices
    // from the vertex shader and turns it into fragments to be colored
    // by the fragment shader. It also performs depth testing, face culling
    // and the scissor test.
    rasterization_state.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization_state.pNext = nullptr;
    rasterization_state.flags = 0;
    rasterization_state.depthClampEnable = VK_FALSE;
    rasterization_state.rasterizerDiscardEnable = VK_FALSE;
    rasterization_state.polygonMode = ( def->state_bits & GLS_POLYMODE_LINE ) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;

    // The shadow map is drawn two-sided, whatever the material says.
    if ( renderPassIndex == RENDER_PASS_SHADOW )
    {
        rasterization_state.cullMode = VK_CULL_MODE_NONE;
    }
    else switch ( def->face_culling )
    {
        case CT_TWO_SIDED:
            rasterization_state.cullMode = VK_CULL_MODE_NONE;
            break;
        case CT_FRONT_SIDED:
            rasterization_state.cullMode = (def->mirror ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT);
            break;
        case CT_BACK_SIDED:
            rasterization_state.cullMode = (def->mirror ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT);
            break;
        default:
            if ( outErr ) *outErr = "create_pipeline: invalid face culling mode";
            return false;
    }

    // how fragments are generated for geometry.
    rasterization_state.frontFace = VK_FRONT_FACE_CLOCKWISE; // Q3 defaults to clockwise vertex order
    if ( def->line_width )
        rasterization_state.lineWidth = (float)def->line_width;
    else
        rasterization_state.lineWidth = 1.0f;

    if ( def->polygon_offset ) {
        const float unitsScale = ( vk.depth_format == VK_FORMAT_D32_SFLOAT ||
                                   vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT ) ? 16.0f : 1.0f;
        rasterization_state.depthBiasEnable = VK_TRUE;
        rasterization_state.depthBiasClamp = 0.0f; // dynamic depth bias state
        rasterization_state.depthBiasConstantFactor = -r_offsetUnits->value * unitsScale;
        rasterization_state.depthBiasSlopeFactor = -r_offsetFactor->value;
    }
    else {
        rasterization_state.depthBiasEnable = VK_FALSE;
        rasterization_state.depthBiasClamp = 0.0f; // dynamic depth bias state
        rasterization_state.depthBiasConstantFactor = 0.0f; // dynamic depth bias state
        rasterization_state.depthBiasSlopeFactor = 0.0f; // dynamic depth bias state
    }
    return true;
}

/*
=================
fill_multisample_state

How many samples, and whether alpha becomes coverage.

The two passes that render into something other than the screen are the ones
with an answer of their own: the screen map has its own sample count, and the
cubemap faces and the shadow atlas are never multisampled at all.
=================
*/
static void fill_multisample_state( renderPass_t renderPassIndex, VkBool32 alphaToCoverage,
    VkPipelineMultisampleStateCreateInfo *multisample_state_out )
{
    VkPipelineMultisampleStateCreateInfo &multisample_state = *multisample_state_out;

    // multisample state
    multisample_state.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample_state.pNext = nullptr;
    multisample_state.flags = 0;
    multisample_state.rasterizationSamples = (renderPassIndex == RENDER_PASS_SCREENMAP) ? (VkSampleCountFlagBits)vk.screenMapSamples : (VkSampleCountFlagBits)vkSamples;
    
    if ( renderPassIndex == RENDER_PASS_CUBEMAP || renderPassIndex == RENDER_PASS_SHADOW )
        multisample_state.rasterizationSamples = (VkSampleCountFlagBits)VK_SAMPLE_COUNT_1_BIT;
    
    multisample_state.sampleShadingEnable = VK_FALSE;
    multisample_state.minSampleShading = 1.0f;
    multisample_state.pSampleMask = nullptr;
    multisample_state.alphaToCoverageEnable = alphaToCoverage;
    multisample_state.alphaToOneEnable = VK_FALSE;

}

/*
=================
fill_depth_stencil_state

The depth test, the depth write, and the stencil test that no longer exists.
=================
*/
static void fill_depth_stencil_state( const Vk_Pipeline_Def *def,
    VkPipelineDepthStencilStateCreateInfo *depth_stencil_state_out )
{
    VkPipelineDepthStencilStateCreateInfo &depth_stencil_state = *depth_stencil_state_out;

    // If you are using a depth and/or stencil buffer, then you also need to configure
    // the depth and stencil tests.
    Com_Memset( &depth_stencil_state, 0, sizeof(depth_stencil_state) );
    depth_stencil_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth_stencil_state.pNext = nullptr;
    depth_stencil_state.flags = 0;
    depth_stencil_state.depthTestEnable = (def->state_bits & GLS_DEPTHTEST_DISABLE) ? VK_FALSE : VK_TRUE;
    depth_stencil_state.depthWriteEnable = (def->state_bits & GLS_DEPTHMASK_TRUE) ? VK_TRUE : VK_FALSE;

    depth_stencil_state.depthCompareOp = (def->state_bits & GLS_DEPTHFUNC_EQUAL) ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;

    // The pre-pass writes depth and nothing else, and it has to write it
    // whatever the stage's own state bits say: a stage that does not write
    if ( def->depth_only ) {
        depth_stencil_state.depthTestEnable = VK_TRUE;
        depth_stencil_state.depthWriteEnable = VK_TRUE;
        depth_stencil_state.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    }
    depth_stencil_state.depthBoundsTestEnable = VK_FALSE;

    // MIG-07: Single-pass Force Sight stencil tagging (passOp = depthFailOp = REPLACE for X-ray through walls).
    if ( def->stencil_ref != 0 && !def->depth_only && vk_format_has_stencil( vk.depth_format ) ) {
        depth_stencil_state.stencilTestEnable = VK_TRUE;
        VkStencilOpState op{};
        op.failOp      = VK_STENCIL_OP_KEEP;
        op.passOp      = VK_STENCIL_OP_REPLACE;
        op.depthFailOp = VK_STENCIL_OP_REPLACE;
        op.compareOp   = VK_COMPARE_OP_ALWAYS;
        op.compareMask = 0xFFu;
        op.writeMask   = 0xFFu;
        op.reference   = def->stencil_ref;
        depth_stencil_state.front = op;
        depth_stencil_state.back  = op;
    } else {
        depth_stencil_state.stencilTestEnable = VK_FALSE;
    }
    depth_stencil_state.minDepthBounds = 0.0f;
    depth_stencil_state.maxDepthBounds = 1.0f;

}

// fill_blend_state
static bool fill_blend_state( const Vk_Pipeline_Def *def, renderPass_t renderPassIndex,
    VkBool32 depthWriteEnable, VkPipelineColorBlendAttachmentState *attachment_blend_state_out,
    VkPipelineColorBlendStateCreateInfo *blend_state_out, int32_t *discard_mode, const char **outErr ) noexcept
{
    VkPipelineColorBlendAttachmentState &attachment_blend_state = *attachment_blend_state_out;
    VkPipelineColorBlendStateCreateInfo &blend_state = *blend_state_out;

    // attachment color blending state
    Com_Memset(&attachment_blend_state, 0, sizeof(attachment_blend_state));
    attachment_blend_state.blendEnable = (def->state_bits & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS)) ? VK_TRUE : VK_FALSE;

    if ( def->depth_only ) {
        attachment_blend_state.blendEnable = VK_FALSE;
    }

    if ( def->depth_only ) {
        attachment_blend_state.colorWriteMask = 0;
    }
    else {
        attachment_blend_state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    }

    if ( attachment_blend_state.blendEnable )
    {
        // set color blend factor.
        if ( !vk_set_pipeline_color_blend_attachment_factor( def, &attachment_blend_state, outErr ) ) {
            return false;
        }

        attachment_blend_state.srcAlphaBlendFactor = attachment_blend_state.srcColorBlendFactor;
        attachment_blend_state.dstAlphaBlendFactor = attachment_blend_state.dstColorBlendFactor;
        attachment_blend_state.colorBlendOp = VK_BLEND_OP_ADD;
        attachment_blend_state.alphaBlendOp = VK_BLEND_OP_ADD;

        if ( def->allow_discard && vkSamples != VK_SAMPLE_COUNT_1_BIT && depthWriteEnable == VK_FALSE ) {
            // try to reduce pixel fillrate for transparent surfaces, this yields 1..10% fps increase when multisampling in enabled
            if ( attachment_blend_state.srcColorBlendFactor == VK_BLEND_FACTOR_SRC_ALPHA && attachment_blend_state.dstColorBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA ) {
                *discard_mode = 1;
            }
            else if ( attachment_blend_state.srcColorBlendFactor == VK_BLEND_FACTOR_ONE && attachment_blend_state.dstColorBlendFactor == VK_BLEND_FACTOR_ONE ) {
                *discard_mode = 2;
            }
        }
    }

    // contains the global color blending settings
    blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend_state.pNext = nullptr;
    blend_state.flags = 0;
    blend_state.logicOpEnable = VK_FALSE;
    blend_state.logicOp = VK_LOGIC_OP_COPY;
    blend_state.attachmentCount = 1;
    blend_state.pAttachments = &attachment_blend_state;

    // The shadow pass has no colour attachment, and a blend state that names
    // one for a subpass that has none is not a mismatch the driver forgives:
    // VUID-VkGraphicsPipelineCreateInfo-renderPass-06055 wants the two counts
    // equal.
    if ( renderPassIndex == RENDER_PASS_SHADOW ) {
        blend_state.attachmentCount = 0;
        blend_state.pAttachments = nullptr;
    }
    blend_state.blendConstants[0] = 0.0f;
    blend_state.blendConstants[1] = 0.0f;
    blend_state.blendConstants[2] = 0.0f;
    blend_state.blendConstants[3] = 0.0f;
    return true;
}

// SHD-17: Pure, thread-safe, noexcept pipeline compiler usable from both main
// thread and df3Jobs load-time prewarm workers. Never touches file-scope mutable
// state, va(), Com_Error(), or VK_SET_OBJECT_NAME().
static bool vk_compile_pipeline_raw( const Vk_Pipeline_Def *def, renderPass_t renderPassIndex,
    VkPipeline *outPipeline, VkResult *outResult, const char **outErr ) noexcept
{
    if ( outPipeline ) *outPipeline = VK_NULL_HANDLE;
    if ( outResult )   *outResult = VK_SUCCESS;
    if ( outErr )      *outErr = nullptr;

    VkPipeline  pipeline = VK_NULL_HANDLE;
    VkShaderModule *vs_module = nullptr;
    VkShaderModule *fs_module = nullptr;
    VkPipelineShaderStageCreateInfo shader_stages[2];
    VkPipelineVertexInputStateCreateInfo vertex_input_state;
    VkPipelineInputAssemblyStateCreateInfo input_assembly_state;
    VkPipelineViewportStateCreateInfo viewport_state;
    VkPipelineRasterizationStateCreateInfo rasterization_state;
    VkPipelineMultisampleStateCreateInfo multisample_state;
    VkPipelineDepthStencilStateCreateInfo depth_stencil_state;
    VkPipelineColorBlendAttachmentState attachment_blend_state = {};
    VkPipelineColorBlendStateCreateInfo blend_state;
    VkPipelineDynamicStateCreateInfo dynamic_state;
    // BND-03: core Vulkan 1.3 dynamic states (no EDS3 extension or fallback needed)
    // so logical pipelines that differ only in cull, mirror front-face, or depth
    // test/write/compare share one VkPipeline PSO handle.
    VkDynamicState dynamic_state_array[8] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_DEPTH_BIAS,
        VK_DYNAMIC_STATE_CULL_MODE,
        VK_DYNAMIC_STATE_FRONT_FACE,
        VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_COMPARE_OP
    };
    VkGraphicsPipelineCreateInfo create_info;

#ifdef USE_VBO_SS
    typedef struct {
        int32_t kFaceCamera;
        int32_t kFaceUp;
        int32_t kFaceFlattened;
        int32_t kFxSprite;
        int32_t kAdditive;
        int32_t kUseFog; 
    } SurfaceSpritesData;
#endif

    struct VertSpecData {
        int32_t hw_fog;
#ifdef USE_VBO_SS
        SurfaceSpritesData ss;
#endif
    } vert_spec_data;
    VkSpecializationMapEntry vert_spec_entries[7];
    VkSpecializationInfo vert_spec_info;

    struct FragSpecData {
        int32_t alpha_test_func; 
        float   alpha_test_value;
        float   depth_fragment;
        int32_t alpha_to_coverage;
        int32_t color_mode;
        int32_t hw_fog;
        int32_t abs_light; 
        int32_t tex_mode;
        int32_t discard_mode;
        float   identity_color;
#ifdef USE_VK_PBR
        int32_t normal_texture_set;
        int32_t env_texture_set;
        int32_t deluxe_mapping;
        float deluxe_specular_scale;
#endif
#ifdef USE_VBO_SS
        SurfaceSpritesData ss;
#endif
    } frag_spec_data; 

    VkSpecializationMapEntry frag_spec_entries[21];
    uint32_t frag_spec_entry_count = 0;
    VkSpecializationInfo frag_spec_info;

    VkBool32 alphaToCoverage = VK_FALSE;
    unsigned int atest_bits;
    unsigned int state_bits = def->state_bits;

    int light = 0;
    if ( def->vk_light_flags & LIGHTDEF_USE_LIGHTMAP )
        light = 1;
    else if ( def->vk_light_flags & LIGHTDEF_USE_LIGHT_VECTOR )
        light = 2;
    else if ( def->vk_light_flags & LIGHTDEF_USE_LIGHT_VERTEX )
        light = 3;
    else if ( def->vk_light_flags & LIGHTDEF_USE_LIGHT_DYNAMIC )
        light = 4;

    int vbo = 0;
    if ( def->vbo_ghoul2 )  vbo = 1;
    if ( def->vbo_mdv || def->vbo_dfw_eval ) vbo = 2;

    // Lightmap shaders are only compiled for world/CPU geometry (vbo == 0) with tx1.
    if ( vbo != 0 && light == 1 )
        light = 0;

    switch ( def->shader_type ) {
        case TYPE_LIQUID:
            // One module each. A liquid face is a world brush face, so there
            // is no skinning variant and no model VBO variant to pick between.
            vs_module = &vk.shaders.liquid_vs;
            fs_module = &vk.shaders.liquid_fs;
        break;
        case TYPE_REFRACTION:
            vs_module = &vk.shaders.refraction_vs[vbo];
            fs_module = &vk.shaders.refraction_fs;
        break;
        case TYPE_SINGLE_TEXTURE_DF:
            state_bits |= GLS_DEPTHMASK_TRUE;
            vs_module = &vk.shaders.vert.gen[vbo][0][0][0][0];    // match vbo vertex layout
            fs_module = &vk.shaders.frag.gen0_df;
            break;

        case TYPE_SINGLE_TEXTURE_IDENTITY:
            if ( vbo != 0 ) {
                vs_module = &vk.shaders.vert.gen[vbo][0][0][0][0];
                fs_module = &vk.shaders.frag.gen[0][0][0][0];
            } else {
                vs_module = &vk.shaders.vert.gen0_ident;
                fs_module = &vk.shaders.frag.gen0_ident;
            }
            break;

        // The plain single-texture vertex shader: position, colour and one set
        // of texture coordinates is all a glyph quad has, and the fragment
        // shader wants exactly those. What is different is entirely on the
        // fragment side.
        case TYPE_SINGLE_TEXTURE_MSDF:
            vs_module = &vk.shaders.vert.gen[0][0][0][0][0];
            fs_module = &vk.shaders.msdf_fs;
            break;

        case TYPE_SKYCUBE:
            vs_module = &vk.shaders.skycube_vs;
            fs_module = &vk.shaders.skycube_fs;
            break;

        case TYPE_SKY_FULLSCREEN:
            vs_module = &vk.shaders.skyfullscreen_vs;
            fs_module = &vk.shaders.skycube_fs;
            break;

        case TYPE_SKY_HORIZON:
            vs_module = &vk.shaders.skyfullscreen_vs;
            fs_module = &vk.shaders.skyhorizon_fs;
            break;

        case TYPE_SKY_ORBITAL:
            vs_module = &vk.shaders.skyfullscreen_vs;
            fs_module = &vk.shaders.skyorbital_fs;
            break;

        case TYPE_FX_PARTICLE:
            vs_module = &vk.shaders.fx_particle_vs;
            fs_module = &vk.shaders.fx_particle_fs;
            break;

        case TYPE_SINGLE_TEXTURE:
            if ( light == 1 ) light = 0;
            if ( def->vbo_instanced ) {
                int instLight = 0;
                if ( light == 2 ) instLight = 1;
                else if ( light == 4 ) instLight = 2;
                vs_module = &vk.shaders.vert.inst[instLight][0];
                fs_module = &vk.shaders.frag.gen[(instLight == 0) ? 0 : (instLight == 1 ? 2 : 4)][0][0][0];
            } else {
                vs_module = &vk.shaders.vert.gen[vbo][light][0][0][0];
                fs_module = &vk.shaders.frag.gen[light][0][0][0];
            }
            break;

        case TYPE_MULTI_TEXTURE_MUL2:
        case TYPE_MULTI_TEXTURE_ADD2_IDENTITY:
        case TYPE_MULTI_TEXTURE_ADD2:
            vs_module = &vk.shaders.vert.gen[vbo][light][1][0][0];
            fs_module = &vk.shaders.frag.gen[light][1][0][0];
            break;

        case TYPE_BLEND2_ADD:
        case TYPE_BLEND2_MUL:
        case TYPE_BLEND2_ALPHA:
        case TYPE_BLEND2_ONE_MINUS_ALPHA:
        case TYPE_BLEND2_MIX_ALPHA:
        case TYPE_BLEND2_MIX_ONE_MINUS_ALPHA:
        case TYPE_BLEND2_DST_COLOR_SRC_ALPHA:
            vs_module = &vk.shaders.vert.gen[vbo][light][1][1][0];
            fs_module = &vk.shaders.frag.gen[light][1][1][0];
            break;

        case TYPE_COLOR_WHITE:
        case TYPE_COLOR_GREEN:
        case TYPE_COLOR_RED:
            vs_module = &vk.shaders.color_vs;
            fs_module = &vk.shaders.color_fs;
            break;

        case TYPE_FOG_ONLY:
            vs_module = &vk.shaders.vert.fog[vbo][def->fog_mode];
            fs_module = &vk.shaders.frag.fog[def->fog_mode];
            break;

        case TYPE_FLARE:
            vs_module = &vk.shaders.flare_vs;
            fs_module = &vk.shaders.flare_fs;
            break;

        case TYPE_VOLUMETRIC_CONE:
            vs_module = &vk.shaders.volumetric_cone_vs;
            fs_module = &vk.shaders.volumetric_cone_fs;
            break;

        default:
            if ( outErr ) *outErr = "create_pipeline: unknown shader type";
            return false;
    }

#ifdef USE_VBO_SS
    if ( def->surface_sprite_flags ) 
    {
        vs_module = &vk.shaders.surface_sprite_vs[0];
        fs_module = &vk.shaders.surface_sprite_fs[0];
    }
#endif

    if ( def->fog_stage ) {
#ifdef USE_VBO_SS
        if ( def->surface_sprite_flags ) {
            vs_module++;
            fs_module++;
        } else
#endif
        switch ( def->shader_type ) {
            case TYPE_FOG_ONLY:
            case TYPE_FLARE:
            case TYPE_VOLUMETRIC_CONE:
            case TYPE_FX_PARTICLE:
            case TYPE_SINGLE_TEXTURE_DF:
            case TYPE_SINGLE_TEXTURE_IDENTITY:
            case TYPE_SINGLE_TEXTURE_MSDF:
            case TYPE_SKYCUBE:
            case TYPE_SKY_FULLSCREEN:
            case TYPE_SKY_HORIZON:
            case TYPE_SKY_ORBITAL:
            case TYPE_COLOR_WHITE:
            case TYPE_COLOR_GREEN:
            case TYPE_COLOR_RED:
            case TYPE_REFRACTION:
            case TYPE_LIQUID:
                break;
            default:
                // switch to fogged modules
                vs_module++;
                fs_module++;
                break;
        }
    }

    set_shader_stage_desc( shader_stages + 0, VK_SHADER_STAGE_VERTEX_BIT, *vs_module, "main" );
    set_shader_stage_desc( shader_stages + 1, VK_SHADER_STAGE_FRAGMENT_BIT, *fs_module, "main" );

    Com_Memset( &vert_spec_data, 0, sizeof(VertSpecData) );
    Com_Memset( &frag_spec_data, 0, sizeof(FragSpecData) );   

    // fragment shader specialization data
    atest_bits = state_bits & GLS_ATEST_BITS;
    switch ( atest_bits ) {
        case GLS_ATEST_GT_0:
            frag_spec_data.alpha_test_func = 1; // not equal
            frag_spec_data.alpha_test_value = 0.0f;
            break;
        case GLS_ATEST_LT_80:
            frag_spec_data.alpha_test_func = 2; // less than
            frag_spec_data.alpha_test_value = 0.5f;
            break;
        case GLS_ATEST_GE_80:
            frag_spec_data.alpha_test_func = 3; // greater or equal
            frag_spec_data.alpha_test_value = 0.5f;
            break;
        case GLS_ATEST_GE_C0:
            frag_spec_data.alpha_test_func = 3;
            frag_spec_data.alpha_test_value = 0.75f;
            break;
        default:
            frag_spec_data.alpha_test_func = 0;
            frag_spec_data.alpha_test_value = 0.0f;
            break;
    };

    // depth fragment threshold
    frag_spec_data.depth_fragment = 0.85f;

    // alpha to coverage
    // vk.alphaToCoverageActive and not the cvar with the sample count beside it.
    // Two of the three terms were a question about the RENDERER's state asked
    // here, once per pipeline, where nothing can answer it out loud;
    // vk_set_multisample answers it once and says so. The third term stays here
    // because it is a property of this pipeline and not of the renderer.
    if ( vk.alphaToCoverageActive && frag_spec_data.alpha_test_func ) {
        frag_spec_data.alpha_to_coverage = 1;
        alphaToCoverage = VK_TRUE;
    }

    // constant color
    switch ( def->shader_type ) {
        default: frag_spec_data.color_mode = 0; break;
        case TYPE_COLOR_GREEN: frag_spec_data.color_mode = 1; break;
        case TYPE_COLOR_RED:   frag_spec_data.color_mode = 2; break;
    }

    // multitexture mode
    switch ( def->shader_type ) {
        case TYPE_MULTI_TEXTURE_MUL2:
        case TYPE_BLEND2_MUL:
            frag_spec_data.tex_mode = 0;
            break;

        case TYPE_MULTI_TEXTURE_ADD2_IDENTITY:
            frag_spec_data.tex_mode = 1;
            break;

        case TYPE_MULTI_TEXTURE_ADD2:
        case TYPE_BLEND2_ADD:
            frag_spec_data.tex_mode = 2;
            break;

        case TYPE_BLEND2_ALPHA:
            frag_spec_data.tex_mode = 3;
            break;

        case TYPE_BLEND2_ONE_MINUS_ALPHA:
            frag_spec_data.tex_mode = 4;
            break;

        case TYPE_BLEND2_MIX_ALPHA:
            frag_spec_data.tex_mode = 5;
            break;

        case TYPE_BLEND2_MIX_ONE_MINUS_ALPHA:
            frag_spec_data.tex_mode = 6;
            break;

        case TYPE_BLEND2_DST_COLOR_SRC_ALPHA:
            frag_spec_data.tex_mode = 7;
            break;

        default:
            break;
    }
        
    frag_spec_data.identity_color = tr.identityLight;

	frag_spec_data.hw_fog = vert_spec_data.hw_fog = vk.hw_fog;

	//
	// vertex module specialization data
	//
    INIT_SPEC_ENTRY_VERT( 0, hw_fog )

    vert_spec_info.mapEntryCount = ARRAY_LEN( vert_spec_entries );
    vert_spec_info.pMapEntries = vert_spec_entries;
    vert_spec_info.dataSize = sizeof( vert_spec_data );
    vert_spec_info.pData = &vert_spec_data;
    shader_stages[0].pSpecializationInfo = &vert_spec_info;     

    //
    // fragment module specialization data
    //
    #define ADD_SPEC_ENTRY_FRAG( id, field ) \
        frag_spec_entries[frag_spec_entry_count].constantID = (id); \
        frag_spec_entries[frag_spec_entry_count].offset = offsetof( FragSpecData, field ); \
        frag_spec_entries[frag_spec_entry_count].size = sizeof( frag_spec_data.field ); \
        frag_spec_entry_count++;

    ADD_SPEC_ENTRY_FRAG( 0,    alpha_test_func )
    ADD_SPEC_ENTRY_FRAG( 1,    alpha_test_value )
    ADD_SPEC_ENTRY_FRAG( 2,    depth_fragment )
    ADD_SPEC_ENTRY_FRAG( 3,    alpha_to_coverage )
    ADD_SPEC_ENTRY_FRAG( 4,    color_mode )
    ADD_SPEC_ENTRY_FRAG( 5,    hw_fog )
    ADD_SPEC_ENTRY_FRAG( 6,    abs_light )
    ADD_SPEC_ENTRY_FRAG( 7,    tex_mode )
    ADD_SPEC_ENTRY_FRAG( 8,    discard_mode )
    ADD_SPEC_ENTRY_FRAG( 9,    identity_color )

#ifdef USE_VK_PBR
    {
        ADD_SPEC_ENTRY_FRAG( 10,    normal_texture_set )
        ADD_SPEC_ENTRY_FRAG( 12,    env_texture_set )
        ADD_SPEC_ENTRY_FRAG( 13,    deluxe_mapping )
        ADD_SPEC_ENTRY_FRAG( 14,    deluxe_specular_scale )

	    if ( ( def->vk_pbr_flags & PBR_HAS_NORMALMAP ) == 0 )
            frag_spec_data.normal_texture_set = -1;

        if ( !vk.cubemapActive )
            frag_spec_data.env_texture_set = -1;

#ifdef HDR_DELUXE_LIGHTMAP
        if ( r_deluxeMapping->integer )
        {
            // deluxe_texture_set = 0: use approx + scale
            frag_spec_data.deluxe_mapping = 0;
            frag_spec_data.deluxe_specular_scale = r_deluxeSpecular->value;

            // enabled+: use deluxe map
            if ( def->vk_pbr_flags & PBR_HAS_DELUXEMAP )
                frag_spec_data.deluxe_mapping = 1;
        }
        else
#endif // HDR_DELUXE_LIGHTMAP
        {
            // use approx + default scale
            // There is no setting for this any more - specular maps are always
            // on, and the fast path is a statement about the device. See vk_init.
            frag_spec_data.deluxe_mapping = -1;
            frag_spec_data.deluxe_specular_scale = 1.0;
        }
    }
#endif

    frag_spec_info.pMapEntries = frag_spec_entries;
    frag_spec_info.dataSize = sizeof( frag_spec_data );
    frag_spec_info.pData = &frag_spec_data;

#ifdef USE_VBO_SS
    if ( def->surface_sprite_flags ) {
        #define SET_SSDEF( field, flag ) \
                vert_spec_data.ss.field = frag_spec_data.ss.field = ((def->surface_sprite_flags & (flag)) ? 1 : 0);
            SET_SSDEF( kFaceCamera,      SSDEF_FACE_CAMERA )
            SET_SSDEF( kFaceUp,          SSDEF_FACE_UP )
            SET_SSDEF( kFaceFlattened,   SSDEF_FLATTENED )
            SET_SSDEF( kFxSprite,        SSDEF_FX_SPRITE )
            SET_SSDEF( kAdditive,        SSDEF_ADDITIVE )
            SET_SSDEF( kUseFog,          SSDEF_USE_FOG )
        #undef SET_SSDEF

        INIT_SPEC_ENTRY_VERT( 1,   ss.kFaceCamera )
        INIT_SPEC_ENTRY_VERT( 2,   ss.kFaceUp )
        INIT_SPEC_ENTRY_VERT( 3,   ss.kFaceFlattened )
        INIT_SPEC_ENTRY_VERT( 4,   ss.kFxSprite )
        INIT_SPEC_ENTRY_VERT( 5,   ss.kAdditive )
        INIT_SPEC_ENTRY_VERT( 6,   ss.kUseFog )

        ADD_SPEC_ENTRY_FRAG( 15,   ss.kFaceCamera )
        ADD_SPEC_ENTRY_FRAG( 16,   ss.kFaceUp )
        ADD_SPEC_ENTRY_FRAG( 17,   ss.kFaceFlattened )
        ADD_SPEC_ENTRY_FRAG( 18,   ss.kFxSprite )
        ADD_SPEC_ENTRY_FRAG( 19,   ss.kAdditive )
        ADD_SPEC_ENTRY_FRAG( 20,   ss.kUseFog )
    }
    else
    {
        const uint32_t num_ss_data = (sizeof(SurfaceSpritesData) / sizeof(int32_t));
        vert_spec_info.mapEntryCount -= num_ss_data;
        vert_spec_info.dataSize -= sizeof( SurfaceSpritesData );

        frag_spec_info.dataSize -= sizeof( SurfaceSpritesData );
    }
#endif
    #undef ADD_SPEC_ENTRY_FRAG
    frag_spec_info.mapEntryCount = frag_spec_entry_count;

    shader_stages[1].pSpecializationInfo = &frag_spec_info;     

    // vertex input state (binding and attributes)
    VkVertexInputBuilder vi;
    if ( !vk_push_vertex_input_binding_attribute( def, &vi, outErr ) ) {
        return false;
    }

    vertex_input_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input_state.pNext = nullptr;
    vertex_input_state.flags = 0;
    vertex_input_state.pVertexBindingDescriptions = vi.bindings;
    vertex_input_state.pVertexAttributeDescriptions = vi.attribs;
    vertex_input_state.vertexBindingDescriptionCount = vi.num_binds;
    vertex_input_state.vertexAttributeDescriptionCount = vi.num_attrs;

    // primitive assembly.
    input_assembly_state.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly_state.pNext = nullptr;
    input_assembly_state.flags = 0;
    input_assembly_state.primitiveRestartEnable = VK_FALSE;

    switch ( def->primitives ) {
        case LINE_LIST:         input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; break;
        case POINT_LIST:        input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; break;
        case TRIANGLE_STRIP:    input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; break;
        default:                input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; break;
    }

    // viewport.
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.pNext = nullptr;
    viewport_state.flags = 0;
    viewport_state.viewportCount = 1;
    viewport_state.pViewports = nullptr; // dynamic viewport state
    viewport_state.scissorCount = 1;
    viewport_state.pScissors = nullptr; // dynamic scissor state

    if ( !fill_rasterization_state( def, renderPassIndex, &rasterization_state, outErr ) ) {
        return false;
    }
    fill_multisample_state( renderPassIndex, alphaToCoverage, &multisample_state );
    fill_depth_stencil_state( def, &depth_stencil_state );
    if ( !fill_blend_state( def, renderPassIndex, depth_stencil_state.depthWriteEnable,
        &attachment_blend_state, &blend_state, &frag_spec_data.discard_mode, outErr ) ) {
        return false;
    }

    // dynamic state
    dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.pNext = nullptr;
    dynamic_state.flags = 0;
    dynamic_state.dynamicStateCount = ARRAY_LEN( dynamic_state_array );
    dynamic_state.pDynamicStates = dynamic_state_array;

    // combine pipeline info
    create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    create_info.pNext = nullptr;
    create_info.flags = 0;

    // NO FRAGMENT SHADER when the pass only wants depth and nothing can
    // discard.
    create_info.stageCount = ( def->depth_only && frag_spec_data.alpha_test_func == 0 )
        ? 1 : ARRAY_LEN(shader_stages);
    create_info.pStages = shader_stages;
    create_info.pVertexInputState = &vertex_input_state;
    create_info.pInputAssemblyState = &input_assembly_state;
    create_info.pTessellationState = nullptr;
    create_info.pViewportState = &viewport_state;
    create_info.pRasterizationState = &rasterization_state;
    create_info.pMultisampleState = &multisample_state;
    create_info.pDepthStencilState = &depth_stencil_state;
    create_info.pColorBlendState = &blend_state;
    create_info.pDynamicState = &dynamic_state;

	create_info.layout = vk_pipeline_layout_for_def( def );

    // The passes on dynamic rendering name their attachment formats instead of
    // a render pass to be compatible with (RG-12).
    VkPipelineRenderingCreateInfo rendering_info;
    Com_Memset( &rendering_info, 0, sizeof( rendering_info ) );
    rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;

    if ( renderPassIndex == RENDER_PASS_SCREENMAP ) {
        // The scene's formats - see vk_begin_open_scene.
        create_info.renderPass = VK_NULL_HANDLE;
        vk_scene_rendering_formats( &rendering_info );
        create_info.pNext = &rendering_info;
    }
    else if ( renderPassIndex == RENDER_PASS_REFRACTION ) {
        // The scene's attachments - see vk_begin_scene_pass.
        create_info.renderPass = VK_NULL_HANDLE;
        vk_scene_rendering_formats( &rendering_info );
        create_info.pNext = &rendering_info;
    }
    else if ( renderPassIndex == RENDER_PASS_CUBEMAP ) {
        // The scene's formats - see vk_begin_open_scene.
        create_info.renderPass = VK_NULL_HANDLE;
        vk_scene_rendering_formats( &rendering_info );
        create_info.pNext = &rendering_info;
    }
    else if ( renderPassIndex == RENDER_PASS_SHADOW ) {
        // Depth only - see vk_begin_shadow_render_pass.
        create_info.renderPass = VK_NULL_HANDLE;
        rendering_info.depthAttachmentFormat = vk.shadow_format;
        create_info.pNext = &rendering_info;
    }
    else {
        // The scene's attachments - see vk_begin_scene_pass.
        create_info.renderPass = VK_NULL_HANDLE;
        vk_scene_rendering_formats( &rendering_info );
        create_info.pNext = &rendering_info;
    }

    create_info.subpass = 0;
    create_info.basePipelineHandle = VK_NULL_HANDLE;
    create_info.basePipelineIndex = -1;

    const VkResult res = vkCreateGraphicsPipelines( vk.device, vk.pipelineCache, 1, &create_info, nullptr, &pipeline );
    if ( outResult )   *outResult = res;
    if ( outPipeline ) *outPipeline = pipeline;
    return ( res == VK_SUCCESS );
}

VkPipeline vk_create_pipeline( const Vk_Pipeline_Def *def, renderPass_t renderPassIndex, uint32_t def_index )
{
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult res = VK_SUCCESS;
    const char *err = nullptr;
    vk_compile_pipeline_raw( def, renderPassIndex, &pipeline, &res, &err );
    if ( err ) {
        Com_Error( ERR_DROP, "%s (shader_type=%i, face_culling=%i)", err, def->shader_type, def->face_culling );
    }
    VK_CHECK( res );
    char nameBuf[64];
    Com_sprintf( nameBuf, sizeof( nameBuf ), "pipeline def#%u, pass#%i", def_index, (int)renderPassIndex );
    VK_SET_OBJECT_NAME( pipeline, nameBuf, VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_EXT );
    vk.pipeline_create_count++;

    return pipeline;
}

static void vk_create_post_process_pipeline( int program_index, uint32_t width, uint32_t height )
{
    VkPipelineShaderStageCreateInfo shader_stages[2];
    VkPipelineVertexInputStateCreateInfo vertex_input_state;
    VkPipelineInputAssemblyStateCreateInfo input_assembly_state;
    VkPipelineRasterizationStateCreateInfo rasterization_state;
    VkPipelineDepthStencilStateCreateInfo depth_stencil_state;
    VkPipelineViewportStateCreateInfo viewport_state;
    VkPipelineMultisampleStateCreateInfo multisample_state;
    VkPipelineColorBlendStateCreateInfo blend_state;
    VkPipelineColorBlendAttachmentState attachment_blend_state;
    VkGraphicsPipelineCreateInfo create_info;
    VkViewport viewport;
    VkRect2D scissor;
    VkPipeline *pipeline;
    VkShaderModule fs_module;
    VkPipelineLayout layout;
    VkSampleCountFlagBits samples;
    const char *pipeline_name;
    qboolean blend;
    qboolean dynamic_vp = qfalse;

    // A THIRD BLEND MODE, and the only one of the three that is a product.
    qboolean multiply;
    struct FragSpecData {
        float gamma;
        float overbright;
        float greyscale;
        float bloom_threshold;
        float bloom_intensity;
        int bloom_threshold_mode;
        int bloom_modulate;
        int dither;
        int depth_r;
        int depth_g;
        int depth_b;
        int tone_map;
    } frag_spec_data;
    VkSpecializationMapEntry frag_spec_entries[12];
    VkSpecializationInfo frag_spec_info;

    // The default for the mode nearly nothing wants, set once rather than in
    // fifteen cases: every one of them already says what it wants of blend, and
    // a case that forgot to say this one would take whatever the stack held.
    multiply = qfalse;
    qboolean alphaBlend = qfalse;
    qboolean transmittanceBlend = qfalse;

    // A pass that draws with dynamic rendering has no render pass for the
    // pipeline to be compatible with; it names its attachment format instead
    // (RG-12). Undefined for every pass that still has one.
    VkFormat dynamic_format = VK_FORMAT_UNDEFINED;

    // And a pass that draws into the scene's attachments names all of them.
    qboolean dynamic_scene = qfalse;

    switch ( program_index ) {
        case 1: // bloom extraction
            pipeline = &vk.bloom_extract_pipeline;
            fs_module = vk.shaders.bloom_fs;
            // dynamic rendering, see vk_bloom.cpp
            dynamic_format = vk.bloom_format;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "bloom extraction pipeline";
            blend = qfalse;
            break;
        case 2: // final bloom blend (FX-08: single-tap composite of CoD:AW mip 0)
            pipeline = &vk.bloom_blend_pipeline;
            fs_module = vk.shaders.bloom_blend_fs;
            // the scene's attachments, see vk_begin_scene_pass
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "bloom blend pipeline";
            blend = qtrue;
            break;
        case 3: // capture buffer extraction
            pipeline = &vk.capture_pipeline;
            fs_module = vk.shaders.gamma_fs;
            // dynamic rendering, see vk_end_frame
            dynamic_format = vk.capture_format;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "capture buffer pipeline";
            blend = qfalse;
            break;
        case 7: // tone map: the scene, with the curve + P4-2 35mm film finish, out to its own image
            pipeline = &vk.tonemap_pipeline;
            fs_module = vk.shaders.tonemap_fs;
            // dynamic rendering, see vk_tonemap
            dynamic_format = vk.color_format;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "tone map pipeline";
            blend = qfalse;
            break;
        case 8: // tone map: the result, back into the frame
            //
            // The same module with the curve switched off, so this is a copy.
            // Multisampled to match the framebuffer it writes into - the main
            // one, through the pass that loads everything and stores depth,
            // which is also what the bloom blend uses and for the same reason.
            pipeline = &vk.tonemap_blend_pipeline;
            fs_module = vk.shaders.tonemap_fs;
            // the scene's attachments, see vk_begin_scene_pass
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_blend;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "tone map blend pipeline";
            blend = qfalse;
            break;
        case 9: // the shadow map, drawn into the corner of the frame
            //
            // Multisampled to match the framebuffer it writes into, exactly as
            // the tone map's second pass is, and for the same reason: it goes
            // through the pass that loads the frame and stores depth.
            pipeline = &vk.shadowmap_debug_pipeline;
            fs_module = vk.shaders.shadowmap_fs;
            // the scene's attachments, see vk_begin_scene_pass
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "shadow map debug pipeline";
            blend = qfalse;
            break;
        case 10: // ambient occlusion, from the resolved depth
            pipeline = &vk.ao_pipeline;
            fs_module = vk.shaders.ao_fs;
            // dynamic rendering, see vk_ao (ENG-65: RGBA16F carries vis, depth, oct bent normal)
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "ambient occlusion pipeline";
            blend = qfalse;
            break;
        case 13: // the occlusion term, multiplied into the frame
            //
            // Through the pass that loads the frame and keeps the depth, and
            // multisampled to match it, exactly as the tone map's second pass
            // and the shadow map's corner are.
            pipeline = &vk.ao_apply_pipeline;
            fs_module = vk.shaders.ao_apply_fs;
            // the scene's attachments, see vk_begin_scene_pass
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "ambient occlusion apply pipeline";
            blend = qfalse;
            multiply = qtrue;
            break;
        case 12: // the occlusion term, averaged with its neighbours
            //
            // The same attachment format as the pass above it, which is all
            // a second target needs to share the description.
            pipeline = &vk.ao_blur_pipeline;
            fs_module = vk.shaders.ao_blur_fs;
            // dynamic rendering, see vk_ao (ENG-65: RGBA16F carries vis, depth, oct bent normal)
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "ambient occlusion blur pipeline";
            blend = qfalse;
            break;
        case 11: // the occlusion term, drawn instead of the frame
            //
            // Multisampled to match the framebuffer it writes into, exactly as
            // the tone map's second pass and the shadow map's corner are: it
            // goes through the pass that loads the frame and stores depth.
            pipeline = &vk.ao_debug_pipeline;
            fs_module = vk.shaders.ao_debug_fs;
            // the scene's attachments, see vk_begin_scene_pass
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "ambient occlusion debug pipeline";
            blend = qfalse;
            break;
        case 14: // FX-03: half-res DoF CoC + colour downsample
            pipeline = &vk.dof_coc_pipeline;
            fs_module = vk.shaders.dof_coc_fs;
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "dof coc pipeline";
            blend = qfalse;
            break;
        case 15: // FX-03: half-res 24-tap disc bokeh gather
            pipeline = &vk.dof_bokeh_pipeline;
            fs_module = vk.shaders.dof_bokeh_fs;
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "dof bokeh pipeline";
            blend = qfalse;
            break;
        case 16: // FX-03: full-res alpha-composite of bokeh onto HDR scene
            pipeline = &vk.dof_composite_pipeline;
            fs_module = vk.shaders.dof_composite_fs;
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "dof composite pipeline";
            blend = qfalse;
            alphaBlend = qtrue;
            break;
        case 17: // MIG-07: stencil-based Force Sight outline & X-ray aura (color-only pass; reads stencil)
            pipeline = &vk.forcesight_pipeline;
            fs_module = vk.shaders.forcesight_fs[ vk.msaaActive ? 1 : 0 ];
            dynamic_format = vk.color_format;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "force sight outline pipeline";
            blend = qfalse;
            alphaBlend = qtrue;
            break;
        case 18: // MIG-01: fullscreen underwater UV-warp + Beer-Lambert absorption
            pipeline = &vk.underwater_pipeline;
            fs_module = vk.shaders.underwater_fs;
            dynamic_format = vk.color_format;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "underwater post-process pipeline";
            blend = qfalse;
            break;
        case 19: // FX-04: camera-only depth-reprojection motion blur
            pipeline = &vk.motion_blur_pipeline;
            fs_module = vk.shaders.motion_blur_fs;
            dynamic_format = vk.color_format;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "motion blur post-process pipeline";
            blend = qfalse;
            break;
        case 20: // FX-06: SMAA 1x luma edge detection
            pipeline = &vk.smaa_edge_pipeline;
            fs_module = vk.shaders.smaa_edge_fs;
            dynamic_format = VK_FORMAT_R8G8_UNORM;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "smaa edge detection pipeline";
            blend = qfalse;
            break;
        case 21: // FX-06: SMAA 1x blending weights
            pipeline = &vk.smaa_weights_pipeline;
            fs_module = vk.shaders.smaa_weights_fs;
            dynamic_format = VK_FORMAT_R8G8B8A8_UNORM;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "smaa blend weights pipeline";
            blend = qfalse;
            break;
        case 22: // FX-06: SMAA 1x neighborhood blend directly onto scene
            pipeline = &vk.smaa_blend_pipeline;
            fs_module = vk.shaders.smaa_blend_fs;
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_blend;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "smaa neighborhood blend pipeline";
            blend = qfalse;
            break;
        case 23: // VOL-27: half-res screen-space sun godrays raymarch
            pipeline = &vk.godrays_march_pipeline;
            fs_module = vk.shaders.godrays_march_fs;
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_godrays;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "godrays march pipeline";
            blend = qfalse;
            break;
        case 24: // VOL-27 / P4-3: half-res 5x5 depth-aware bilateral blur (set 0 = raw, set 1 = scene_depth)
            pipeline = &vk.godrays_blur_pipeline;
            fs_module = vk.shaders.godrays_blur_fs;
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_blend;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "godrays blur pipeline";
            blend = qfalse;
            break;
        case 25: // VOL-27 / P4-3: full-res HDR volumetric composite (inScatter + scene * transmittance)
            pipeline = &vk.godrays_apply_pipeline;
            fs_module = vk.shaders.godrays_apply_fs;
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "godrays apply pipeline";
            blend = qfalse;
            transmittanceBlend = qtrue;
            break;
        case 26: // UI-69: Dual Kawase 5-tap downsample (dynamic viewport per mip)
            pipeline = &vk.kawase_down_pipeline;
            fs_module = vk.shaders.kawase_down_fs;
            dynamic_format = VK_FORMAT_R8G8B8A8_UNORM;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "kawase downsample pipeline";
            blend = qfalse;
            dynamic_vp = qtrue;
            break;
        case 27: // UI-69: Dual Kawase 8-tap upsample (dynamic viewport per mip)
            pipeline = &vk.kawase_up_pipeline;
            fs_module = vk.shaders.kawase_up_fs;
            dynamic_format = VK_FORMAT_R8G8B8A8_UNORM;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "kawase upsample pipeline";
            blend = qfalse;
            dynamic_vp = qtrue;
            break;
        case 28: // UI-69: Dual Kawase final upsample composite onto scene color
            pipeline = &vk.kawase_composite_pipeline;
            fs_module = vk.shaders.kawase_up_fs;
            dynamic_scene = qtrue;
            layout = vk.pipeline_layout_post_process;
            samples = (VkSampleCountFlagBits)vkSamples;
            pipeline_name = "kawase composite pipeline";
            blend = qfalse;
            break;
        case 29: // PRF-04: 4x4 Lanczos2 upscaler + gamma onto swapchain
            pipeline = &vk.upscale_lanczos_pipeline;
            fs_module = vk.shaders.upscale_lanczos_fs;
            dynamic_format = vk.present_format.format;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "upscale lanczos2 pipeline";
            blend = qfalse;
            break;
        case 30: // PRF-04: AMD FSR 1.0 EASU pass -> R16G16B16A16_SFLOAT
            pipeline = &vk.fsr_easu_pipeline;
            fs_module = vk.shaders.fsr_easu_fs;
            dynamic_format = VK_FORMAT_R16G16B16A16_SFLOAT;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "fsr 1.0 easu pipeline";
            blend = qfalse;
            break;
        case 31: // PRF-04: AMD FSR 1.0 RCAS + gamma onto swapchain
            pipeline = &vk.fsr_rcas_pipeline;
            fs_module = vk.shaders.fsr_rcas_fs;
            dynamic_format = vk.present_format.format;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "fsr 1.0 rcas pipeline";
            blend = qfalse;
            break;
        case 6: // depth resolve
            pipeline = &vk.depth_resolve_pipeline;
            // The one shader in the renderer that knows whether multisampling
            // is on, so that nothing else has to.
            fs_module = vk.shaders.depth_resolve_fs[ vk.msaaActive ? 1 : 0 ];
            // dynamic rendering, see vk_depth_resolve
            dynamic_format = VK_FORMAT_R32_SFLOAT;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "depth resolve pipeline";
            blend = qfalse;
            break;
#ifdef VK_PBR_BRDFLUT
        case 5: // generate brdf LUT
            pipeline = &vk.brdflut_pipeline;
            fs_module = vk.shaders.brdflut_fs;
            // dynamic rendering, see vk_create_brfdlut
            dynamic_format = VK_FORMAT_R16G16_SFLOAT;
            layout = vk.pipeline_layout_brdflut;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "brdf LUT pipeline";
            blend = qfalse;
            break;
#endif
        default: // gamma correction
            pipeline = &vk.gamma_pipeline;
            fs_module = vk.shaders.gamma_fs;
            // dynamic rendering, see vk_end_frame
            dynamic_format = vk.present_format.format;
            layout = vk.pipeline_layout_post_process;
            samples = VK_SAMPLE_COUNT_1_BIT;
            pipeline_name = "gamma-correction pipeline";
            blend = qfalse;
            break;
    }

    if ( *pipeline != VK_NULL_HANDLE ) {
        vk_wait_idle();
        vkDestroyPipeline( vk.device, *pipeline, nullptr );
        *pipeline = VK_NULL_HANDLE;
    }

    vertex_input_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input_state.pNext = nullptr;
    vertex_input_state.flags = 0;
    vertex_input_state.vertexBindingDescriptionCount = 0;
    vertex_input_state.pVertexBindingDescriptions = nullptr;
    vertex_input_state.vertexAttributeDescriptionCount = 0;
    vertex_input_state.pVertexBindingDescriptions = nullptr;

    // vertex shader
    shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shader_stages[0].module = vk.shaders.gamma_vs;
    shader_stages[0].pName = "main";
    shader_stages[0].pNext = nullptr;
    shader_stages[0].flags = 0;
    shader_stages[0].pSpecializationInfo = nullptr;

    // fragment shader
    shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shader_stages[1].module = fs_module;
    shader_stages[1].pName = "main";
    shader_stages[1].pNext = nullptr;
    shader_stages[1].flags = 0;

    frag_spec_data.gamma = 1.0 / (r_gamma->value);
    // Constant id 1 is no longer read by gamma.frag - the overbright arrives
    // there as a push constant now, because which pass owns it is a per-frame
    // answer. Left filled so the block's layout is unchanged for the other
    // shaders that share it.
    frag_spec_data.overbright = (float)(1 << tr.overbrightBits);
    frag_spec_data.greyscale = r_greyscale->value;
    frag_spec_data.bloom_threshold = r_bloom_threshold->value;
    frag_spec_data.bloom_intensity = r_bloom_intensity->value;
    frag_spec_data.bloom_threshold_mode = r_bloom_threshold_mode->integer;
    frag_spec_data.bloom_modulate = r_bloom_modulate->integer;
    frag_spec_data.dither = r_dither->integer;

    // The curve rides on the pipeline that carries the scene OUT to its own
    // image. The one that brings it back is the same shader module with the
    // curve off, which makes it a copy - and makes "was a curve applied" one
    // question with one answer rather than two that can disagree.
    frag_spec_data.tone_map = ( program_index == 7 ) ? r_toneMap->integer : 0;

    if ( !vk_surface_format_color_depth( vk.present_format.format, &frag_spec_data.depth_r, &frag_spec_data.depth_g, &frag_spec_data.depth_b ) )
        CL_RefPrintf(PRINT_ALL, "Format %s not recognized, dither to assume 8bpc\n", vk_format_string(vk.base_format.format));

    INIT_SPEC_ENTRY_FRAG( 0,    gamma )
    INIT_SPEC_ENTRY_FRAG( 1,    overbright )
    INIT_SPEC_ENTRY_FRAG( 2,    greyscale )
    INIT_SPEC_ENTRY_FRAG( 3,    bloom_threshold )
    INIT_SPEC_ENTRY_FRAG( 4,    bloom_intensity )
    INIT_SPEC_ENTRY_FRAG( 5,    bloom_threshold_mode )
    INIT_SPEC_ENTRY_FRAG( 6,    bloom_modulate )
    INIT_SPEC_ENTRY_FRAG( 7,    dither )
    INIT_SPEC_ENTRY_FRAG( 8,    depth_r )
    INIT_SPEC_ENTRY_FRAG( 9,    depth_g )
    INIT_SPEC_ENTRY_FRAG( 10,   depth_b )
    INIT_SPEC_ENTRY_FRAG( 11,   tone_map )

    frag_spec_info.mapEntryCount = ARRAY_LEN( frag_spec_entries );
    frag_spec_info.pMapEntries = frag_spec_entries;
    frag_spec_info.dataSize = sizeof(frag_spec_data);
    frag_spec_info.pData = &frag_spec_data;

    shader_stages[1].pSpecializationInfo = &frag_spec_info;

    //
    // Primitive assembly.
    //
    input_assembly_state.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly_state.pNext = nullptr;
    input_assembly_state.flags = 0;
    input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    input_assembly_state.primitiveRestartEnable = VK_FALSE;

    //
    // Viewport.
    //
    if ( program_index == 0 || program_index == 29 || program_index == 31 ) {
        // gamma correction / final upscaler blit onto swapchain
        viewport.x = 0.0 + vk.blitX0;
        viewport.y = 0.0 + vk.blitY0;
        viewport.width = gls.windowWidth - vk.blitX0 * 2;
        viewport.height = gls.windowHeight - vk.blitY0 * 2;
    }
    else {
        // other post-processing
        viewport.x = 0.0;
        viewport.y = 0.0;
        viewport.width = width;
        viewport.height = height;
    }

    viewport.minDepth = 0.0;
    viewport.maxDepth = 1.0;

    scissor.offset.x = viewport.x;
    scissor.offset.y = viewport.y;
    scissor.extent.width = viewport.width;
    scissor.extent.height = viewport.height;

    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.pNext = nullptr;
    viewport_state.flags = 0;
    viewport_state.viewportCount = 1;
    viewport_state.pViewports = &viewport;
    viewport_state.scissorCount = 1;
    viewport_state.pScissors = &scissor;

    //
    // Rasterization.
    //
    rasterization_state.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization_state.pNext = nullptr;
    rasterization_state.flags = 0;
    rasterization_state.depthClampEnable = VK_FALSE;
    rasterization_state.rasterizerDiscardEnable = VK_FALSE;
    rasterization_state.polygonMode = VK_POLYGON_MODE_FILL;
    //rasterization_state.cullMode = VK_CULL_MODE_BACK_BIT; // VK_CULL_MODE_NONE;
    rasterization_state.cullMode = VK_CULL_MODE_NONE;
    rasterization_state.frontFace = VK_FRONT_FACE_CLOCKWISE; // Q3 defaults to clockwise vertex order
    rasterization_state.depthBiasEnable = VK_FALSE;
    rasterization_state.depthBiasConstantFactor = 0.0f;
    rasterization_state.depthBiasClamp = 0.0f;
    rasterization_state.depthBiasSlopeFactor = 0.0f;
    rasterization_state.lineWidth = 1.0f;

    multisample_state.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample_state.pNext = nullptr;
    multisample_state.flags = 0;
    multisample_state.rasterizationSamples = samples;
    multisample_state.sampleShadingEnable = VK_FALSE;
    multisample_state.minSampleShading = 1.0f;
    multisample_state.pSampleMask = nullptr;
    multisample_state.alphaToCoverageEnable = VK_FALSE;
    multisample_state.alphaToOneEnable = VK_FALSE;

    Com_Memset(&attachment_blend_state, 0, sizeof(attachment_blend_state));
    attachment_blend_state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if ( alphaBlend ) {
        attachment_blend_state.blendEnable = VK_TRUE;
        attachment_blend_state.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        attachment_blend_state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment_blend_state.colorBlendOp = VK_BLEND_OP_ADD;
        attachment_blend_state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment_blend_state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    else if ( multiply ) {
        attachment_blend_state.blendEnable = VK_TRUE;
        attachment_blend_state.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        attachment_blend_state.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment_blend_state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment_blend_state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    }
    else if ( transmittanceBlend ) {
        // P4-3 (ENG-36): premultiplied-alpha volumetric radiative transfer:
        // dst.rgb = src.rgb * 1 + dst.rgb * src.a (inScatter + scene * transmittance).
        attachment_blend_state.blendEnable = VK_TRUE;
        attachment_blend_state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        attachment_blend_state.colorBlendOp = VK_BLEND_OP_ADD;
        attachment_blend_state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment_blend_state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    else if ( blend ) {
        attachment_blend_state.blendEnable = VK_TRUE;
        attachment_blend_state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    }
    else {
        attachment_blend_state.blendEnable = VK_FALSE;
    }

    blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend_state.pNext = nullptr;
    blend_state.flags = 0;
    blend_state.logicOpEnable = VK_FALSE;
    blend_state.logicOp = VK_LOGIC_OP_COPY;
    blend_state.attachmentCount = 1;
    blend_state.pAttachments = &attachment_blend_state;
    blend_state.blendConstants[0] = 0.0f;
    blend_state.blendConstants[1] = 0.0f;
    blend_state.blendConstants[2] = 0.0f;
    blend_state.blendConstants[3] = 0.0f;

    Com_Memset( &depth_stencil_state, 0, sizeof(depth_stencil_state) );

    depth_stencil_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth_stencil_state.pNext = nullptr;
    depth_stencil_state.flags = 0;
    depth_stencil_state.depthTestEnable = VK_FALSE;
    depth_stencil_state.depthWriteEnable = VK_FALSE;
    depth_stencil_state.depthCompareOp = VK_COMPARE_OP_NEVER;
    depth_stencil_state.depthBoundsTestEnable = VK_FALSE;
    depth_stencil_state.stencilTestEnable = VK_FALSE;
    depth_stencil_state.minDepthBounds = 0.0f;
    depth_stencil_state.maxDepthBounds = 1.0f;

    create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    create_info.pNext = nullptr;
    create_info.flags = 0;
    create_info.stageCount = 2;
    create_info.pStages = shader_stages;
    create_info.pVertexInputState = &vertex_input_state;
    create_info.pInputAssemblyState = &input_assembly_state;
    create_info.pTessellationState = nullptr;
    create_info.pViewportState = &viewport_state;
    create_info.pRasterizationState = &rasterization_state;
    create_info.pMultisampleState = &multisample_state;
    create_info.pDepthStencilState = (program_index == 2) ? &depth_stencil_state : nullptr;
    create_info.pDepthStencilState = &depth_stencil_state;
    VkDynamicState dyn_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn_state_info{};
    dyn_state_info.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn_state_info.dynamicStateCount = 2;
    dyn_state_info.pDynamicStates = dyn_states;

    create_info.pColorBlendState = &blend_state;
    create_info.pDynamicState = dynamic_vp ? &dyn_state_info : nullptr;
    create_info.layout = layout;
    create_info.renderPass = VK_NULL_HANDLE;

    // NO RENDER PASS: the attachment format instead, for the passes that draw
    // with vkCmdBeginRendering (RG-12).
    VkPipelineRenderingCreateInfo rendering_info;
    if ( dynamic_format != VK_FORMAT_UNDEFINED || dynamic_scene ) {
        Com_Memset( &rendering_info, 0, sizeof( rendering_info ) );
        rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        if ( dynamic_scene ) {
            vk_scene_rendering_formats( &rendering_info );
        } else {
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachmentFormats = &dynamic_format;
        }
        rendering_info.pNext = create_info.pNext;
        create_info.pNext = &rendering_info;
    }
    create_info.subpass = 0;
    create_info.basePipelineHandle = VK_NULL_HANDLE;
    create_info.basePipelineIndex = -1;

    VK_CHECK( vkCreateGraphicsPipelines( vk.device, vk.pipelineCache, 1, &create_info, nullptr, pipeline ) );
    VK_SET_OBJECT_NAME( *pipeline, pipeline_name, VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_EXT );
}

static void vk_create_blur_pipeline( const char *name, int program_index, uint32_t index, uint32_t width, uint32_t height, qboolean horizontal_pass )
{
    VkPipelineShaderStageCreateInfo shader_stages[2];
    VkPipelineVertexInputStateCreateInfo vertex_input_state;
    VkPipelineInputAssemblyStateCreateInfo input_assembly_state;
    VkPipelineRasterizationStateCreateInfo rasterization_state;
    VkPipelineViewportStateCreateInfo viewport_state;
    VkPipelineMultisampleStateCreateInfo multisample_state;
    VkPipelineColorBlendStateCreateInfo blend_state;
    VkPipelineColorBlendAttachmentState attachment_blend_state;
    VkGraphicsPipelineCreateInfo create_info;
    VkViewport viewport;
    VkRect2D scissor;
    VkPipeline *pipeline;
    VkFormat dynamic_format = VK_FORMAT_UNDEFINED;	// see the post-process pipelines

    switch( program_index ){
        case 1:
            pipeline = &vk.bloom_blur_pipeline[index];
            // dynamic rendering, see vk_bloom.cpp
            dynamic_format = vk.bloom_format;
            break;
        default:
            return;	// only the bloom (1) blur
    }

    if ( *pipeline != VK_NULL_HANDLE ) {
        vk_wait_idle();
        vkDestroyPipeline( vk.device, *pipeline, nullptr );
        *pipeline = VK_NULL_HANDLE;
    }

    vertex_input_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertex_input_state.pNext = nullptr;
    vertex_input_state.flags = 0;
    vertex_input_state.vertexBindingDescriptionCount = 0;
    vertex_input_state.pVertexBindingDescriptions = nullptr;
    vertex_input_state.vertexAttributeDescriptionCount = 0;
    vertex_input_state.pVertexBindingDescriptions = nullptr;

    // vertex shader
    shader_stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shader_stages[0].module = vk.shaders.gamma_vs;
    shader_stages[0].pName = "main";
    shader_stages[0].pNext = nullptr;
    shader_stages[0].flags = 0;
    shader_stages[0].pSpecializationInfo = nullptr;

    // fragment shader
    shader_stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    // FX-08: horizontal_pass == qtrue marks CoD:AW 13-tap downsample,
    // qfalse marks 3x3 tent additive upsample.
    shader_stages[1].module = horizontal_pass ? vk.shaders.bloom_down_fs : vk.shaders.bloom_up_fs;
    shader_stages[1].pName = "main";
    shader_stages[1].pNext = nullptr;
    shader_stages[1].flags = 0;
    shader_stages[1].pSpecializationInfo = nullptr;

    //
    // Primitive assembly.
    //
    input_assembly_state.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly_state.pNext = nullptr;
    input_assembly_state.flags = 0;
    input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    input_assembly_state.primitiveRestartEnable = VK_FALSE;

    //
    // Viewport.
    //
    viewport.x = 0.0;
    viewport.y = 0.0;
    viewport.width = width;
    viewport.height = height;
    viewport.minDepth = 0.0;
    viewport.maxDepth = 1.0;

    scissor.offset.x = viewport.x;
    scissor.offset.y = viewport.y;
    scissor.extent.width = viewport.width;
    scissor.extent.height = viewport.height;

    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.pNext = nullptr;
    viewport_state.flags = 0;
    viewport_state.viewportCount = 1;
    viewport_state.pViewports = &viewport;
    viewport_state.scissorCount = 1;
    viewport_state.pScissors = &scissor;

    //
    // Rasterization.
    //
    rasterization_state.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization_state.pNext = nullptr;
    rasterization_state.flags = 0;
    rasterization_state.depthClampEnable = VK_FALSE;
    rasterization_state.rasterizerDiscardEnable = VK_FALSE;
    rasterization_state.polygonMode = VK_POLYGON_MODE_FILL;
    //rasterization_state.cullMode = VK_CULL_MODE_BACK_BIT; // VK_CULL_MODE_NONE;
    rasterization_state.cullMode = VK_CULL_MODE_NONE;
    rasterization_state.frontFace = VK_FRONT_FACE_CLOCKWISE; // Q3 defaults to clockwise vertex order
    rasterization_state.depthBiasEnable = VK_FALSE;
    rasterization_state.depthBiasConstantFactor = 0.0f;
    rasterization_state.depthBiasClamp = 0.0f;
    rasterization_state.depthBiasSlopeFactor = 0.0f;
    rasterization_state.lineWidth = 1.0f;

    multisample_state.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample_state.pNext = nullptr;
    multisample_state.flags = 0;
    multisample_state.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    multisample_state.sampleShadingEnable = VK_FALSE;
    multisample_state.minSampleShading = 1.0f;
    multisample_state.pSampleMask = nullptr;
    multisample_state.alphaToCoverageEnable = VK_FALSE;
    multisample_state.alphaToOneEnable = VK_FALSE;

    Com_Memset( &attachment_blend_state, 0, sizeof(attachment_blend_state) );
    if ( program_index == 1 && !horizontal_pass ) {
        // FX-08: additive 3x3 tent upsample accumulates onto the finer mip.
        attachment_blend_state.blendEnable = VK_TRUE;
        attachment_blend_state.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.colorBlendOp = VK_BLEND_OP_ADD;
        attachment_blend_state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment_blend_state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        attachment_blend_state.alphaBlendOp = VK_BLEND_OP_ADD;
    } else {
        attachment_blend_state.blendEnable = VK_FALSE;
    }
    attachment_blend_state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend_state.pNext = nullptr;
    blend_state.flags = 0;
    blend_state.logicOpEnable = VK_FALSE;
    blend_state.logicOp = VK_LOGIC_OP_COPY;
    blend_state.attachmentCount = 1;
    blend_state.pAttachments = &attachment_blend_state;
    blend_state.blendConstants[0] = 0.0f;
    blend_state.blendConstants[1] = 0.0f;
    blend_state.blendConstants[2] = 0.0f;
    blend_state.blendConstants[3] = 0.0f;

    create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    create_info.pNext = nullptr;
    create_info.flags = 0;
    create_info.stageCount = 2;
    create_info.pStages = shader_stages;
    create_info.pVertexInputState = &vertex_input_state;
    create_info.pInputAssemblyState = &input_assembly_state;
    create_info.pTessellationState = nullptr;
    create_info.pViewportState = &viewport_state;
    create_info.pRasterizationState = &rasterization_state;
    create_info.pMultisampleState = &multisample_state;
    create_info.pDepthStencilState = nullptr;
    create_info.pColorBlendState = &blend_state;
    create_info.pDynamicState = nullptr;
    create_info.layout = vk.pipeline_layout_post_process; // one input attachment
    create_info.renderPass = VK_NULL_HANDLE;

    // NO RENDER PASS: the attachment format instead, for the passes that draw
    // with vkCmdBeginRendering (RG-12).
    VkPipelineRenderingCreateInfo rendering_info;
    if ( dynamic_format != VK_FORMAT_UNDEFINED ) {
        Com_Memset( &rendering_info, 0, sizeof( rendering_info ) );
        rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        rendering_info.colorAttachmentCount = 1;
        rendering_info.pColorAttachmentFormats = &dynamic_format;
        rendering_info.pNext = create_info.pNext;
        create_info.pNext = &rendering_info;
    }
    create_info.subpass = 0;
    create_info.basePipelineHandle = VK_NULL_HANDLE;
    create_info.basePipelineIndex = -1;

    VK_CHECK( vkCreateGraphicsPipelines( vk.device, vk.pipelineCache, 1, &create_info, nullptr, pipeline ) );
    VK_SET_OBJECT_NAME( *pipeline, va( "%s %s blur pipeline %i", name, horizontal_pass ? "horizontal" : "vertical", index / 2 + 1 ), VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_EXT );
}

// AND WHETHER BUILDING THEM LATER WOULD REMOVE THE WORK OR ONLY MOVE IT - SHD-14.
static int64_t	vk_pipeGenLoadNs;
static int64_t	vk_pipeGenFrameNs;
static int64_t	vk_pipeGenInitNs;
static int		vk_pipeGenLoadCount;
static int		vk_pipeGenFrameCount;
static int		vk_pipeGenInitCount;
static int64_t	vk_pipeWorstFrameNs;
static uint32_t	vk_pipeWorstIndex;

static qboolean vk_defer_pipeline_compile = qfalse;

void vk_set_pipeline_defer( qboolean defer )
{
	vk_defer_pipeline_compile = defer;
}

qboolean vk_pipeline_eager( void )
{
	if ( vk_defer_pipeline_compile ) {
		return qfalse;
	}
	if ( r_lazyPipelines != nullptr && r_lazyPipelines->integer ) {
		return qfalse;
	}

	return qtrue;
}

void vk_pipeline_bound( uint32_t index )
{
	if ( index < vk.pipelines_count ) {
		vk.pipelines[index].everBound = qtrue;
	}
}

static uint32_t vk_alloc_pipeline( const Vk_Pipeline_Def *def ) {
    VK_Pipeline_t* pipeline;

    if (vk.pipelines_count >= MAX_VK_PIPELINES) {
        Com_Error(ERR_DROP, "alloc_pipeline: MAX_VK_PIPELINES reached");
    }
    else {
        int j;
        pipeline = &vk.pipelines[vk.pipelines_count];
        pipeline->def = *def;
        for (j = 0; j < RENDER_PASS_COUNT; j++) {
            pipeline->handle[j] = VK_NULL_HANDLE;
        }
        return vk.pipelines_count++;
    }
}

// Open-addressing hash cache mapping static PSO key (with Vulkan 1.3 dynamic
// cull/front-face/depth states stripped) -> owned VkPipeline handle (BND-03).
// Dynamically rehashes above 70% load so probing is always bounded and O(1).
struct PsoCacheEntry {
    df3::vk_pipe::Key key;
    VkPipeline        handle;
    uint32_t          minOwner;
    qboolean          used;
};

constexpr uint32_t kPsoCacheInitialSize = 8192;
static std::vector<PsoCacheEntry> s_psoCache;
static uint32_t      s_psoUniqueCount = 0;
static uint32_t      s_psoReuseHits = 0;

static void vk_pso_cache_ensure( void ) {
    if ( s_psoCache.empty() ) {
        s_psoCache.assign( kPsoCacheInitialSize, PsoCacheEntry{} );
    }
}

static void vk_pso_cache_rehash( uint32_t newCap ) {
    std::vector<PsoCacheEntry> next( newCap, PsoCacheEntry{} );
    const uint32_t mask = newCap - 1u;
    for ( const PsoCacheEntry &e : s_psoCache ) {
        if ( !e.used ) {
            continue;
        }
        uint32_t slot = static_cast<uint32_t>( e.key.Hash() ) & mask;
        for ( uint32_t probes = 0; probes < newCap; ++probes ) {
            if ( !next[slot].used ) {
                next[slot] = e;
                break;
            }
            slot = ( slot + 1u ) & mask;
        }
    }
    s_psoCache.swap( next );
}

static VkPipeline vk_pso_cache_find( const df3::vk_pipe::Key &key, uint32_t ownerIndex ) {
    if ( s_psoCache.empty() ) {
        return VK_NULL_HANDLE;
    }
    const uint32_t cap = static_cast<uint32_t>( s_psoCache.size() );
    const uint32_t mask = cap - 1u;
    uint32_t slot = static_cast<uint32_t>( key.Hash() ) & mask;
    for ( uint32_t probes = 0; probes < cap && s_psoCache[slot].used; ++probes ) {
        if ( s_psoCache[slot].key == key ) {
            if ( ownerIndex < s_psoCache[slot].minOwner ) {
                s_psoCache[slot].minOwner = ownerIndex;
            }
            return s_psoCache[slot].handle;
        }
        slot = ( slot + 1u ) & mask;
    }
    return VK_NULL_HANDLE;
}

static void vk_pso_cache_insert( const df3::vk_pipe::Key &key, VkPipeline handle, uint32_t ownerIndex ) {
    vk_pso_cache_ensure();
    if ( ( s_psoUniqueCount + 1u ) * 10u >= static_cast<uint32_t>( s_psoCache.size() ) * 7u ) {
        vk_pso_cache_rehash( static_cast<uint32_t>( s_psoCache.size() ) * 2u );
    }
    const uint32_t cap = static_cast<uint32_t>( s_psoCache.size() );
    const uint32_t mask = cap - 1u;
    uint32_t slot = static_cast<uint32_t>( key.Hash() ) & mask;
    for ( uint32_t probes = 0; probes < cap; ++probes ) {
        if ( !s_psoCache[slot].used ) {
            s_psoCache[slot].key = key;
            s_psoCache[slot].handle = handle;
            s_psoCache[slot].minOwner = ownerIndex;
            s_psoCache[slot].used = qtrue;
            s_psoUniqueCount++;
            return;
        }
        if ( s_psoCache[slot].key == key ) {
            s_psoCache[slot].handle = handle;
            if ( ownerIndex < s_psoCache[slot].minOwner ) {
                s_psoCache[slot].minOwner = ownerIndex;
            }
            return;
        }
        slot = ( slot + 1u ) & mask;
    }
}

static void vk_pso_cache_destroy_all( void ) {
    for ( PsoCacheEntry &e : s_psoCache ) {
        if ( e.used && e.handle != VK_NULL_HANDLE ) {
            vkDestroyPipeline( vk.device, e.handle, nullptr );
            vk.pipeline_create_count--;
        }
        e = PsoCacheEntry{};
    }
    s_psoUniqueCount = 0;
    vk_defer_pipeline_compile = qfalse;
}

static void vk_pso_cache_destroy_from( uint32_t base ) {
    if ( base == 0 ) {
        vk_pso_cache_destroy_all();
        return;
    }
    std::vector<PsoCacheEntry> kept;
    kept.reserve( s_psoUniqueCount );
    for ( PsoCacheEntry &e : s_psoCache ) {
        if ( !e.used ) {
            continue;
        }
        if ( e.minOwner >= base ) {
            if ( e.handle != VK_NULL_HANDLE ) {
                vkDestroyPipeline( vk.device, e.handle, nullptr );
                vk.pipeline_create_count--;
            }
        } else {
            kept.push_back( e );
        }
        e = PsoCacheEntry{};
    }
    s_psoUniqueCount = 0;
    for ( const PsoCacheEntry &e : kept ) {
        vk_pso_cache_insert( e.key, e.handle, e.minOwner );
    }
}

VkPipeline vk_gen_pipeline( uint32_t index ) {
    if (index < vk.pipelines_count) {
        VK_Pipeline_t* pipeline = vk.pipelines + index;
		const renderPass_t pass = vk.renderPassIndex;
		if ( pipeline->handle[ pass ] == VK_NULL_HANDLE ) {
			const bool msaa = ( vkSamples != VK_SAMPLE_COUNT_1_BIT );
			const df3::vk_pipe::Key psoKey = df3::vk_pipe::PackPsoKey(
				vk_def_to_key_fields( &pipeline->def ),
				static_cast<uint32_t>( pass ), msaa );

			VkPipeline cached = vk_pso_cache_find( psoKey, index );
			if ( cached != VK_NULL_HANDLE ) {
				pipeline->handle[ pass ] = cached;
				s_psoReuseHits++;
				return cached;
			}

			const int64_t	began = Sys_Nanoseconds();
			int64_t			took;

			pipeline->handle[ pass ] = vk_create_pipeline( &pipeline->def, pass, index );
			if ( pipeline->handle[ pass ] != VK_NULL_HANDLE ) {
				vk_pso_cache_insert( psoKey, pipeline->handle[ pass ], index );
			}

			took = Sys_Nanoseconds() - began;

			if ( tr.mapLoading ) {
				vk_pipeGenLoadNs += took;
				vk_pipeGenLoadCount++;
			} else if ( vk.frame_count > 0 ) {
				vk_pipeGenFrameNs += took;
				vk_pipeGenFrameCount++;

				if ( took > vk_pipeWorstFrameNs ) {
					vk_pipeWorstFrameNs = took;
					vk_pipeWorstIndex = index;
				}
			} else {
				vk_pipeGenInitNs += took;
				vk_pipeGenInitCount++;
			}
		}
		return pipeline->handle[ pass ];
    }
    else {
        return VK_NULL_HANDLE;
    }
}

// SHD-17: Parallel load-time PSO prewarming across all registered logical
// pipelines for RENDER_PASS_MAIN using df3Jobs + shared vk.pipelineCache.
void vk_prewarm_pipelines( void )
{
	vk_defer_pipeline_compile = qfalse;

	if ( vk.device == VK_NULL_HANDLE || !vk_pipeline_eager() ) {
		return;
	}

	const renderPass_t pass = RENDER_PASS_MAIN;
	const bool msaa = ( vkSamples != VK_SAMPLE_COUNT_1_BIT );

	std::vector<df3::vk_pipe::PrewarmCandidate> candidates;
	candidates.reserve( vk.pipelines_count );
	for ( uint32_t i = 0; i < vk.pipelines_count; ++i ) {
		VK_Pipeline_t *p = &vk.pipelines[i];
		if ( p->handle[pass] != VK_NULL_HANDLE ) {
			continue;
		}
		const df3::vk_pipe::Key psoKey = df3::vk_pipe::PackPsoKey(
			vk_def_to_key_fields( &p->def ),
			static_cast<uint32_t>( pass ), msaa );

		VkPipeline cached = vk_pso_cache_find( psoKey, i );
		if ( cached != VK_NULL_HANDLE ) {
			p->handle[pass] = cached;
			s_psoReuseHits++;
			continue;
		}
		candidates.push_back( df3::vk_pipe::PrewarmCandidate{ i, psoKey } );
	}

	if ( candidates.empty() ) {
		return;
	}

	const df3::vk_pipe::PrewarmBatch batch = df3::vk_pipe::PlanPrewarmBatch( candidates );
	const uint32_t jobCount = static_cast<uint32_t>( batch.jobs.size() );

	struct PrewarmWorkItem {
		Vk_Pipeline_Def		def;
		uint32_t			ownerIndex;
		df3::vk_pipe::Key	psoKey;
		VkPipeline			handle;
		VkResult			result;
		const char			*err;
	};

	std::vector<PrewarmWorkItem> work( jobCount );
	for ( uint32_t j = 0; j < jobCount; ++j ) {
		const uint32_t idx = batch.jobs[j].defIndex;
		work[j].def = vk.pipelines[idx].def;
		work[j].ownerIndex = idx;
		work[j].psoKey = batch.jobs[j].psoKey;
		work[j].handle = VK_NULL_HANDLE;
		work[j].result = VK_SUCCESS;
		work[j].err = nullptr;
	}

	const int64_t began = Sys_Nanoseconds();
	if ( jobCount >= 2 && df3Jobs::WorkerCount() > 0 ) {
		df3Jobs::Counter counter;
		df3Jobs::Dispatch(
			[]( void *user, unsigned idx ) noexcept {
				auto *items = static_cast<PrewarmWorkItem *>( user );
				PrewarmWorkItem &item = items[idx];
				vk_compile_pipeline_raw( &item.def, RENDER_PASS_MAIN, &item.handle, &item.result, &item.err );
			},
			work.data(),
			jobCount,
			1,
			&counter );
		df3Jobs::Wait( &counter );
	} else {
		for ( uint32_t j = 0; j < jobCount; ++j ) {
			PrewarmWorkItem &item = work[j];
			vk_compile_pipeline_raw( &item.def, RENDER_PASS_MAIN, &item.handle, &item.result, &item.err );
		}
	}
	const int64_t took = Sys_Nanoseconds() - began;

	for ( uint32_t j = 0; j < jobCount; ++j ) {
		PrewarmWorkItem &item = work[j];
		if ( item.err ) {
			Com_Error( ERR_DROP, "%s (shader_type=%i, face_culling=%i)",
				item.err, item.def.shader_type, item.def.face_culling );
			return;
		}
		VK_CHECK( item.result );
		char nameBuf[64];
		Com_sprintf( nameBuf, sizeof( nameBuf ), "pipeline def#%u, pass#%i", item.ownerIndex, (int)pass );
		VK_SET_OBJECT_NAME( item.handle, nameBuf, VK_DEBUG_REPORT_OBJECT_TYPE_PIPELINE_EXT );
		vk.pipeline_create_count++;
		vk_pso_cache_insert( item.psoKey, item.handle, item.ownerIndex );
	}

	for ( const df3::vk_pipe::PrewarmAlias &a : batch.aliases ) {
		const PrewarmWorkItem &item = work[a.jobIndex];
		vk.pipelines[a.defIndex].handle[pass] = item.handle;
		if ( a.defIndex != item.ownerIndex ) {
			s_psoReuseHits++;
		}
	}

	vk_pipeGenLoadNs += took;
	vk_pipeGenLoadCount += static_cast<int>( jobCount );
}

// WHAT LOOKING A PIPELINE UP COSTS, AND WHAT CREATING ONE COSTS - LOAD-05.
int64_t	vk_pipeSearchNs;
int64_t	vk_pipeGenNs;
int64_t	vk_pipeSearchSteps;
int		vk_pipeLookups;
int		vk_pipeAllocated;


void vk_pipeline_cost_report( void ) {
    if ( vk_pipeLookups <= 0 ) {
        return;
    }

    CL_RefPrintf( PRINT_ALL, "pipelines: %i lookup(s), %i allocated, %i in all (%u unique PSOs, %u dynamic-state reuses); "
        "%i ms searching over %i.%01i M step(s), %i ms creating\n",
        vk_pipeLookups, vk_pipeAllocated, (int)vk.pipelines_count,
        s_psoUniqueCount, s_psoReuseHits,
        (int)( vk_pipeSearchNs / 1000000 ),
        (int)( vk_pipeSearchSteps / 1000000 ),
        (int)( ( vk_pipeSearchSteps % 1000000 ) * 10 / 1000000 ),
        (int)( vk_pipeGenNs / 1000000 ) );

    {
        uint32_t	i;
        int			bound = 0;

        for ( i = 0; i < vk.pipelines_count; i++ ) {
            if ( vk.pipelines[i].everBound ) {
                bound++;
            }
        }

        CL_RefPrintf( PRINT_ALL,
            "  %-12s %i in the load (%i ms), %i in a frame (%i ms, worst %i ms "
            "on pipeline %u), %i at startup (%i ms); %i of %i ever bound\n",
            "built", vk_pipeGenLoadCount, (int)( vk_pipeGenLoadNs / 1000000 ),
            vk_pipeGenFrameCount, (int)( vk_pipeGenFrameNs / 1000000 ),
            (int)( vk_pipeWorstFrameNs / 1000000 ), vk_pipeWorstIndex,
            vk_pipeGenInitCount, (int)( vk_pipeGenInitNs / 1000000 ),
            bound, (int)vk.pipelines_count );
    }

    vk_pipeGenLoadNs = 0;
    vk_pipeGenFrameNs = 0;
    vk_pipeGenInitNs = 0;
    vk_pipeGenLoadCount = 0;
    vk_pipeGenFrameCount = 0;
    vk_pipeGenInitCount = 0;
    vk_pipeWorstFrameNs = 0;
    vk_pipeWorstIndex = 0;

    vk_pipeSearchNs = 0;
    vk_pipeGenNs = 0;
    vk_pipeSearchSteps = 0;
    vk_pipeLookups = 0;
    vk_pipeAllocated = 0;
}

// Open-addressing hash index over vk.pipelines[0..vk.pipelines_count-1]
// keyed by packed 128-bit bit-key (no padded-struct memcmp - BND-03).
constexpr uint32_t kPipeHashSize = 32768; // 4x MAX_VK_PIPELINES (8192), power of two
constexpr uint32_t kPipeHashMask = kPipeHashSize - 1;
static uint32_t          s_pipeHashSlots[kPipeHashSize]; // stores (pipelineIndex + 1), 0 = empty
static df3::vk_pipe::Key s_pipeLogicalKeys[MAX_VK_PIPELINES];
static uint32_t          s_pipeHashCount = 0;

static void vk_pipe_hash_reset( void ) {
    Com_Memset( s_pipeHashSlots, 0, sizeof( s_pipeHashSlots ) );
    s_pipeHashCount = 0;
}

static void vk_pipe_hash_insert( uint32_t index ) {
    const df3::vk_pipe::Key key = df3::vk_pipe::PackLogicalKey( vk_def_to_key_fields( &vk.pipelines[index].def ) );
    s_pipeLogicalKeys[index] = key;
    uint32_t slot = static_cast<uint32_t>( key.Hash() ) & kPipeHashMask;
    for ( uint32_t probes = 0; probes < kPipeHashSize; ++probes ) {
        if ( s_pipeHashSlots[slot] == 0 ) {
            s_pipeHashSlots[slot] = index + 1;
            return;
        }
        slot = ( slot + 1 ) & kPipeHashMask;
    }
}

static void vk_pipe_hash_sync( void ) {
    if ( vk.pipelines_count < s_pipeHashCount ) {
        vk_pipe_hash_reset();
    }
    while ( s_pipeHashCount < vk.pipelines_count ) {
        vk_pipe_hash_insert( s_pipeHashCount );
        s_pipeHashCount++;
    }
}

uint32_t vk_find_pipeline_ext( uint32_t base, const Vk_Pipeline_Def *def, qboolean use ) {
    if ( vk.device == VK_NULL_HANDLE ) {
        return 0;
    }

    uint32_t index = UINT32_MAX;
    const int64_t searchStart = Sys_Nanoseconds();

    vk_pipeLookups++;
    vk_pipe_hash_sync();

    const df3::vk_pipe::Key key = df3::vk_pipe::PackLogicalKey( vk_def_to_key_fields( def ) );
    uint32_t slot = static_cast<uint32_t>( key.Hash() ) & kPipeHashMask;
    for ( uint32_t probes = 0; probes < kPipeHashSize && s_pipeHashSlots[slot] != 0; ++probes ) {
        const uint32_t cand = s_pipeHashSlots[slot] - 1;
        vk_pipeSearchSteps++;
        if ( cand >= base && s_pipeLogicalKeys[cand] == key ) {
            index = cand;
            goto found;
        }
        slot = ( slot + 1 ) & kPipeHashMask;
    }

    index = vk_alloc_pipeline(def);
    vk_pipe_hash_sync();
    vk_pipeAllocated++;

found:
    vk_pipeSearchNs += Sys_Nanoseconds() - searchStart;

    if (use) {
        const int64_t genStart = Sys_Nanoseconds();

        vk_gen_pipeline(index);

        vk_pipeGenNs += Sys_Nanoseconds() - genStart;
    }

    return index;
}

// vk_pipeline_layout_for_def
static VkPipelineLayout vk_pipeline_layout_for_def( const Vk_Pipeline_Def *def )
{
#ifdef USE_VBO_SS
	if ( def->surface_sprite_flags )
		return vk.pipeline_layout_surface_sprite;
#endif
	return vk.pipeline_layout;
}

/*
================
vk_pipeline_layout

The layout a pipeline in the table was created with, by index.

Out of range answers the default layout rather than nothing: the caller is about
to bind descriptor sets and a null layout is a crash, while the default one is
what a pipeline that does not exist would have had. vk_bind_pipeline reports the
missing index separately and the draw is skipped.
================
*/
VkPipelineLayout vk_pipeline_layout( uint32_t pipeline )
{
	if ( pipeline >= vk.pipelines_count ) {
		return vk.pipeline_layout;
	}

	return vk_pipeline_layout_for_def( &vk.pipelines[pipeline].def );
}

void vk_get_pipeline_def( uint32_t pipeline, Vk_Pipeline_Def *def ) {
    if (pipeline >= vk.pipelines_count) {
        Com_Memset(def, 0, sizeof(*def));
    }
    else {
        Com_Memcpy(def, &vk.pipelines[pipeline].def, sizeof(*def));
    }
}

void vk_alloc_persistent_pipelines( void )
{
    unsigned int state_bits;
    Vk_Pipeline_Def def;

    vk_debug("Create skybox pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.shader_type = TYPE_SINGLE_TEXTURE_IDENTITY;
        def.face_culling = CT_FRONT_SIDED;
        def.polygon_offset = qfalse;
        def.mirror = qfalse;

        vk.std_pipeline.skybox_pipeline = vk_find_pipeline_ext(0, &def, qtrue);
    }

    vk_debug("Create worldeffect pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.face_culling = CT_TWO_SIDED;
        def.polygon_offset = qfalse;
        def.mirror = qfalse;

        def.state_bits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
        vk.std_pipeline.worldeffect_pipeline[0] = vk_find_pipeline_ext(0, &def, qtrue);

        def.state_bits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
        vk.std_pipeline.worldeffect_pipeline[1] = vk_find_pipeline_ext(0, &def, qtrue);
    }

    vk_debug("Create Q3 stencil shadows pipeline \n");
    // Five pipelines used to be built here: four shadow-volume ones, front and
    // back sided times mirrored and not, and one full-screen quad that darkened
    // whatever the stencil buffer had marked. All of them are gone with the
    // technique; see tr_shadows.cpp for what it was and why.

    vk_debug("Create fog and dlights pipeline \n");
    {
        unsigned int fog_state_bits[2] = {
            GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHFUNC_EQUAL, // fogPass == FP_EQUAL
            GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA // fogPass == FP_LE
        };
        //unsigned int dlight_state_bits[2] = {
        //    GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL,	// modulated
        //    GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHFUNC_EQUAL			// additive
        //};
        qboolean polygon_offset[2] = { qfalse, qtrue };
        int i, j, k, m;

        Com_Memset(&def, 0, sizeof(def));
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.mirror = qfalse;

        for (i = 0; i < 2; i++)
        {
            unsigned fog_state = fog_state_bits[i];
            //unsigned dlight_state = dlight_state_bits[i];

            for (j = 0; j < 3; j++)
            {
                def.face_culling = (cullType_t)j; // cullType_t value

                for (k = 0; k < 2; k++)
                {
                    def.polygon_offset = polygon_offset[k];
#ifdef USE_FOG_ONLY
                    def.shader_type = TYPE_FOG_ONLY;
#else
                    def.shader_type = TYPE_SINGLE_TEXTURE;
#endif
                    def.state_bits = fog_state;

                    // Both fog shaders, every time, so the choice can be made
                    // at draw. The volumetric one is only ever built for the
                    // exponential mode: the linear path has no world position
                    // in the fragment shader to march from.
                    for ( m = 0; m < 2; m++ )
                    {
                        def.fog_mode = ( m == 0 ) ? (int)vk.hw_fog : 2;

                        if ( m == 1 && vk.hw_fog != 1 )
                            continue;

                        def.vbo_ghoul2 = qfalse;
                        def.vbo_mdv = qfalse;
                        vk.std_pipeline.fog_pipelines[0][m][i][j][k] = vk_find_pipeline_ext(0, &def, qtrue);
#ifdef USE_VBO                 
                        if ( vk.vboGhoul2Active ) {
                            def.vbo_ghoul2 = qtrue;
                            vk.std_pipeline.fog_pipelines[1][m][i][j][k] = vk_find_pipeline_ext(0, &def, qtrue);
                            def.vbo_ghoul2 = qfalse;
                        }

                        if ( vk.vboMdvActive ) {
                            def.vbo_mdv = qtrue;
                            vk.std_pipeline.fog_pipelines[2][m][i][j][k] = vk_find_pipeline_ext(0, &def, qtrue);
                            def.vbo_mdv = qfalse;
                        }
#endif
                    }

                    def.fog_mode = 0;
                   // def.shader_type = TYPE_SINGLE_TEXTURE;
                   // def.state_bits = dlight_state;
                }
            }
        }
    }

    // VOL-32: GPU depth-sampled billboard flare pipeline (zero CPU readback).
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHTEST_DISABLE;
        def.face_culling = CT_TWO_SIDED;
        def.shader_type = TYPE_FLARE;
        def.primitives = TRIANGLE_LIST;
        vk.std_pipeline.flare_pipeline = vk_find_pipeline_ext(0, &def, qtrue);
    }

    // ENG-58 / ENG-59: Additive 3D volumetric thruster plume & lamp light cone pipeline.
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
        def.face_culling = CT_TWO_SIDED;
        def.shader_type = TYPE_VOLUMETRIC_CONE;
        def.primitives = TRIANGLE_LIST;
        vk.std_pipeline.volumetric_cone_pipeline = vk_find_pipeline_ext(0, &def, qtrue);
    }

    // FX-17 / VOL-12 / VOL-07: Vulkan SSBO-instanced billboard/ribbon/fire/weather pipelines.
    {
        static const unsigned int fxBlendBits[4] = {
            GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA, // Alpha
            GLS_SRCBLEND_ONE       | GLS_DSTBLEND_ONE,                 // Additive
            GLS_SRCBLEND_ONE       | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA, // Premul
            GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE                  // AlphaAdditive
        };
        for (int b = 0; b < 4; ++b) {
            for (int dh = 0; dh < 2; ++dh) {
                Com_Memset(&def, 0, sizeof(def));
                def.state_bits = fxBlendBits[b];
                if (dh == 1) {
                    // UX-01: RFX_FLAG_DEPTH_HACK disables depth testing for wall-penetrating X-ray conduits.
                    def.state_bits |= GLS_DEPTHTEST_DISABLE;
                }
                def.face_culling = CT_TWO_SIDED;
                def.shader_type = TYPE_FX_PARTICLE;
                def.primitives = TRIANGLE_LIST;
                vk.std_pipeline.fx_particle_pipeline[b][dh] = vk_find_pipeline_ext(0, &def, qtrue);
            }
        }
    }

    vk_debug("Create surface beam pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
        def.face_culling = CT_FRONT_SIDED;
        def.primitives = TRIANGLE_STRIP;

        vk.std_pipeline.surface_beam_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    // axis for missing models
    vk_debug("Create surface axis pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_DEFAULT;
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.face_culling = CT_TWO_SIDED;
        def.primitives = LINE_LIST;
        if (vk.wideLines)
            def.line_width = 3;
        vk.std_pipeline.surface_axis_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    // debug pipelines
    state_bits = GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE;

    vk_debug("Create tris debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_WHITE;
        def.face_culling = CT_FRONT_SIDED;
        vk.std_pipeline.tris_debug_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create tris mirror debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_WHITE;
        def.face_culling = CT_BACK_SIDED;
        vk.std_pipeline.tris_mirror_debug_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create tris green debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_GREEN;
        def.face_culling = CT_FRONT_SIDED;
        vk.std_pipeline.tris_debug_green_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create tris mirror green debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_GREEN;
        def.face_culling = CT_BACK_SIDED;
        vk.std_pipeline.tris_mirror_debug_green_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create tris red debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_RED;
        def.face_culling = CT_FRONT_SIDED;
        vk.std_pipeline.tris_debug_red_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create tris mirror red debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = state_bits;
        def.shader_type = TYPE_COLOR_RED;
        def.face_culling = CT_BACK_SIDED;
        vk.std_pipeline.tris_mirror_debug_red_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create normals debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_DEPTHMASK_TRUE;
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.primitives = LINE_LIST;
        vk.std_pipeline.normals_debug_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }


    vk_debug("Create surface debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));

        def.state_bits = GLS_DEPTHMASK_TRUE | GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
        def.shader_type = TYPE_SINGLE_TEXTURE;
        vk.std_pipeline.surface_debug_pipeline_solid = vk_find_pipeline_ext(0, &def, qfalse);

    }

    vk_debug("Create surface debug outline pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_POLYMODE_LINE | GLS_DEPTHMASK_TRUE | GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE;
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.primitives = LINE_LIST;
        vk.std_pipeline.surface_debug_pipeline_outline = vk_find_pipeline_ext(0, &def, qfalse);
    }

    vk_debug("Create images debug pipeline \n");
    {
        Com_Memset(&def, 0, sizeof(def));
        def.state_bits = GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
        def.shader_type = TYPE_SINGLE_TEXTURE;
        def.primitives = TRIANGLE_STRIP;
        vk.std_pipeline.images_debug_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
    }
}

void vk_create_pipelines( void )
{
    if ( vk.device == VK_NULL_HANDLE ) {
        return;
    }

    vk_alloc_persistent_pipelines();

    vk.pipelines_world_base = vk.pipelines_count;
}

#ifdef VK_PBR_BRDFLUT
static void vk_create_brdflut_pipeline( void )
{
    if( !vk.cubemapActive )
        return;

    uint32_t size = 512;

    vk_create_post_process_pipeline( 5, size, size );
}
#endif

static void vk_create_bloom_pipelines( void )
{
    if ( !vk.bloomActive )
        return;

    uint32_t widths[VK_NUM_BLOOM_MIPS];
    uint32_t heights[VK_NUM_BLOOM_MIPS];
    uint32_t i;

    widths[0]  = MAX( 1u, (uint32_t)gls.captureWidth / 2u );
    heights[0] = MAX( 1u, (uint32_t)gls.captureHeight / 2u );
    for ( i = 1; i < VK_NUM_BLOOM_MIPS; i++ ) {
        widths[i]  = MAX( 1u, widths[i - 1] / 2u );
        heights[i] = MAX( 1u, heights[i - 1] / 2u );
    }

    // FX-08: extract directly to half-res mip 0, then 4 CoD:AW 13-tap downsamples
    // (indices 0..3 writing mip 1..4) and 4 additive 3x3 tent upsamples
    // (indices 4..7 writing mip 3..0).
    vk_create_post_process_pipeline( 1, widths[0], heights[0] );

    for ( i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
        vk_create_blur_pipeline( "bloom down", 1, i, widths[i + 1], heights[i + 1], qtrue );
    }
    for ( i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
        const uint32_t dstMip = ( VK_NUM_BLOOM_MIPS - 2 ) - i;
        vk_create_blur_pipeline( "bloom up", 1, ( VK_NUM_BLOOM_MIPS - 1 ) + i, widths[dstMip], heights[dstMip], qfalse );
    }

    vk_create_post_process_pipeline( 2, glConfig.vidWidth, glConfig.vidHeight ); // post process blending
}

void vk_update_post_process_pipelines( void )
{
    if ( vk.device == VK_NULL_HANDLE ) {
        return;
    }

    // update gamma shader + Lanczos2 upscaler
    vk_create_post_process_pipeline(0, 0, 0);
    vk_create_post_process_pipeline(29, 0, 0);

    if ( vk.upscaleActive ) {
        vk_create_post_process_pipeline( 30, vk.upscale.width, vk.upscale.height );
        vk_create_post_process_pipeline( 31, 0, 0 );
    }

    if ( vk.tonemapActive ) {
        vk_create_post_process_pipeline( 7, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 8, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 18, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 19, glConfig.vidWidth, glConfig.vidHeight );
    }

    if ( vk.dofActive ) {
        vk_create_post_process_pipeline( 14, vk.dof.width, vk.dof.height );
        vk_create_post_process_pipeline( 15, vk.dof.width, vk.dof.height );
        vk_create_post_process_pipeline( 16, glConfig.vidWidth, glConfig.vidHeight );
    }

    if ( vk.smaaActive ) {
        vk_create_post_process_pipeline( 20, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 21, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 22, glConfig.vidWidth, glConfig.vidHeight );
    }

    if ( vk.godraysActive ) {
        vk_create_post_process_pipeline( 23, vk.godrays.width, vk.godrays.height );
        vk_create_post_process_pipeline( 24, vk.godrays.width, vk.godrays.height );
        vk_create_post_process_pipeline( 25, glConfig.vidWidth, glConfig.vidHeight );
    }
    if ( vk.backdropBlur.level_count > 0 ) {
        vk_create_post_process_pipeline( 26, vk.backdropBlur.width[0], vk.backdropBlur.height[0] );
        vk_create_post_process_pipeline( 27, vk.backdropBlur.width[0], vk.backdropBlur.height[0] );
        vk_create_post_process_pipeline( 28, glConfig.vidWidth, glConfig.vidHeight );
    }

    if ( vk.aoActive ) {
        vk_create_post_process_pipeline( 10, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 12, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 13, glConfig.vidWidth, glConfig.vidHeight );
        vk_create_post_process_pipeline( 11, glConfig.vidWidth, glConfig.vidHeight );
    }

    // Whether or not r_shadowMapDebug is set, for the same reason the depth
    // resolve is built whether or not soft particles are on: a pipeline that
    // only exists when a cvar was set at launch is a pipeline that is null the
    // first time the cvar is set at runtime.
    if ( vk.shadowMapActive ) {
        // The corner, baked in. Post-processing pipelines carry a STATIC
        // viewport - there is no dynamic state on any of them - so a
        // vkCmdSetViewport before the draw does nothing at all, which is what
        // the first version of this did and why the map came out stretched
        // across the whole frame.
        vk_create_post_process_pipeline( 9, vk_shadow_debug_width(), vk_shadow_debug_side() );
    }

    if ( vk.capture.image ) {
        // update capture pipeline
        vk_create_post_process_pipeline( 3, gls.captureWidth, gls.captureHeight );
    }

    // Created whether or not soft particles are on, because the render pass and
    // the one-pixel target exist either way and a pipeline is cheap. Creating
    // it only when the cvar is set is how the dynamic glow descriptors got
    // themselves a segfault - see vk_init_descriptors.
    vk_create_post_process_pipeline( 6, glConfig.vidWidth, glConfig.vidHeight ); // depth resolve

    if ( vk.color_image_view ) {
        vk_create_post_process_pipeline( 17, glConfig.vidWidth, glConfig.vidHeight ); // MIG-07 Force Sight
    }

    vk_create_bloom_pipelines();
#ifdef VK_PBR_BRDFLUT
    vk_create_brdflut_pipeline();
#endif
}

void vk_destroy_world_pipelines( uint32_t base )
{
    vk_pso_cache_destroy_from( base );
    for ( uint32_t i = base; i < vk.pipelines_count; i++ ) {
        Com_Memset( &vk.pipelines[i], 0, sizeof( vk.pipelines[0] ) );
    }
    if ( base < vk.pipelines_count ) {
        vk.pipelines_count = base;
    }
    vk_pipe_hash_reset();
}

void vk_destroy_pipelines( qboolean reset )
{
    uint32_t i;

    // Destroy all deduplicated GPU VkPipeline handles via PSO cache (BND-03).
    vk_pso_cache_destroy_all();

    for ( i = 0; i < vk.pipelines_count; i++ ) {
        for ( uint32_t j = 0; j < RENDER_PASS_COUNT; j++ ) {
            vk.pipelines[i].handle[j] = VK_NULL_HANDLE;
        }
    }

    if ( reset ) {
        Com_Memset( &vk.pipelines, 0, sizeof(vk.pipelines) );
        vk.pipelines_count = 0;
        vk_pipe_hash_reset();
    }

    if ( vk.gamma_pipeline ) {
        vkDestroyPipeline( vk.device, vk.gamma_pipeline, nullptr );
        vk.gamma_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.depth_resolve_pipeline ) {
        vkDestroyPipeline( vk.device, vk.depth_resolve_pipeline, nullptr );
        vk.depth_resolve_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.forcesight_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.forcesight_pipeline, nullptr );
        vk.forcesight_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.underwater_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.underwater_pipeline, nullptr );
        vk.underwater_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.motion_blur_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.motion_blur_pipeline, nullptr );
        vk.motion_blur_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.smaa_edge_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.smaa_edge_pipeline, nullptr );
        vk.smaa_edge_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.smaa_weights_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.smaa_weights_pipeline, nullptr );
        vk.smaa_weights_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.smaa_blend_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.smaa_blend_pipeline, nullptr );
        vk.smaa_blend_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.godrays_march_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.godrays_march_pipeline, nullptr );
        vk.godrays_march_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.godrays_blur_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.godrays_blur_pipeline, nullptr );
        vk.godrays_blur_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.godrays_apply_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.godrays_apply_pipeline, nullptr );
        vk.godrays_apply_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.kawase_down_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.kawase_down_pipeline, nullptr );
        vk.kawase_down_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.kawase_up_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.kawase_up_pipeline, nullptr );
        vk.kawase_up_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.upscale_lanczos_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.upscale_lanczos_pipeline, nullptr );
        vk.upscale_lanczos_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.fsr_easu_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.fsr_easu_pipeline, nullptr );
        vk.fsr_easu_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.fsr_rcas_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.fsr_rcas_pipeline, nullptr );
        vk.fsr_rcas_pipeline = VK_NULL_HANDLE;
    }
    if ( vk.kawase_composite_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.kawase_composite_pipeline, nullptr );
        vk.kawase_composite_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.ao_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.ao_pipeline, nullptr );
        vk.ao_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.ao_blur_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.ao_blur_pipeline, nullptr );
        vk.ao_blur_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.ao_apply_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.ao_apply_pipeline, nullptr );
        vk.ao_apply_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.ao_debug_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.ao_debug_pipeline, nullptr );
        vk.ao_debug_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.tonemap_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.tonemap_pipeline, nullptr );
        vk.tonemap_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.shadowmap_debug_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.shadowmap_debug_pipeline, nullptr );
        vk.shadowmap_debug_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.tonemap_blend_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.tonemap_blend_pipeline, nullptr );
        vk.tonemap_blend_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.bloom_extract_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.bloom_extract_pipeline, nullptr );
        vk.bloom_extract_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.bloom_blend_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.bloom_blend_pipeline, nullptr );
        vk.bloom_blend_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.dof_coc_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.dof_coc_pipeline, nullptr );
        vk.dof_coc_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.dof_bokeh_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.dof_bokeh_pipeline, nullptr );
        vk.dof_bokeh_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.dof_composite_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.dof_composite_pipeline, nullptr );
        vk.dof_composite_pipeline = VK_NULL_HANDLE;
    }

    if ( vk.capture_pipeline ) {
        vkDestroyPipeline( vk.device, vk.capture_pipeline, nullptr );
        vk.capture_pipeline = VK_NULL_HANDLE;
    }

    for ( i = 0; i < ARRAY_LEN( vk.bloom_blur_pipeline ); i++ ) {
        if ( vk.bloom_blur_pipeline[i] != VK_NULL_HANDLE ) {
            vkDestroyPipeline( vk.device, vk.bloom_blur_pipeline[i], nullptr );
            vk.bloom_blur_pipeline[i] = VK_NULL_HANDLE;
        }
    }

#ifdef VK_PBR_BRDFLUT
    if( vk.brdflut_pipeline != VK_NULL_HANDLE ) {
        vkDestroyPipeline( vk.device, vk.brdflut_pipeline, nullptr );
        vk.brdflut_pipeline = VK_NULL_HANDLE;
    }
#endif
}

void vk_alloc_image_descriptor_set( VkDescriptorSet *outSet, VkDescriptorPool *outPool )
{
    *outSet = VK_NULL_HANDLE;
    *outPool = VK_NULL_HANDLE;

    VkResult lastRes = VK_SUCCESS;
    const df3::DescAllocResult res = df3::vk_desc_pool_chain_alloc(
        vk.image_descriptor_pools,
        df3::kVkMaxImageDescPools,
        vk.image_descriptor_pool_count,
        vk.image_descriptor_pool_active,
        *outSet,
        *outPool,
        [&]( VkDescriptorPool &createdPool ) -> bool {
            VkDescriptorPoolSize poolSize;
            poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            poolSize.descriptorCount = df3::kVkImageDescPoolChunkSets;

            VkDescriptorPoolCreateInfo desc;
            desc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            desc.pNext = nullptr;
            desc.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
            desc.maxSets = df3::kVkImageDescPoolChunkSets;
            desc.poolSizeCount = 1;
            desc.pPoolSizes = &poolSize;

            const uint32_t slot = vk.image_descriptor_pool_count;
            lastRes = vkCreateDescriptorPool( vk.device, &desc, nullptr, &vk.image_descriptor_pools[slot] );
            if ( lastRes != VK_SUCCESS ) {
                return false;
            }
            createdPool = vk.image_descriptor_pools[slot];
            if ( slot > 0 ) {
                CL_RefPrintf( PRINT_DEVELOPER, "Vulkan: grew image descriptor pool chain to %u chunk(s) (%u sets)\n",
                    slot + 1u, ( slot + 1u ) * df3::kVkImageDescPoolChunkSets );
            }
            return true;
        },
        [&]( VkDescriptorPool pool, VkDescriptorSet &allocatedSet ) -> df3::DescAllocResult {
            VkDescriptorSetAllocateInfo alloc;
            alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            alloc.pNext = nullptr;
            alloc.descriptorPool = pool;
            alloc.descriptorSetCount = 1;
            alloc.pSetLayouts = &vk.set_layout_sampler;

            lastRes = vkAllocateDescriptorSets( vk.device, &alloc, &allocatedSet );
            if ( lastRes == VK_SUCCESS ) {
                return df3::DescAllocResult::Ok;
            }
            if ( lastRes == VK_ERROR_OUT_OF_POOL_MEMORY || lastRes == VK_ERROR_FRAGMENTED_POOL ) {
                return df3::DescAllocResult::PoolExhausted;
            }
            return df3::DescAllocResult::FatalError;
        } );

    if ( res != df3::DescAllocResult::Ok ) {
        if ( lastRes < 0 ) {
            vk_check_result( lastRes, "vk_alloc_image_descriptor_set", __FILE__, __LINE__ );
        }
        Com_Error( ERR_FATAL, "Vulkan: image descriptor pool chain exhausted (%u pools x %u sets)",
            vk.image_descriptor_pool_count, df3::kVkImageDescPoolChunkSets );
    }
}

void vk_free_image_descriptor_set( VkDescriptorPool pool, VkDescriptorSet *set )
{
    if ( !set || *set == VK_NULL_HANDLE ) {
        return;
    }
    if ( vk.device != VK_NULL_HANDLE ) {
        VkDescriptorPool owner = ( pool != VK_NULL_HANDLE ) ? pool : vk.descriptor_pool;
        if ( owner != VK_NULL_HANDLE ) {
            VK_CHECK( vkFreeDescriptorSets( vk.device, owner, 1, set ) );
        }
    }
    *set = VK_NULL_HANDLE;
}

void vk_reset_image_descriptor_pools( void )
{
    if ( vk.device == VK_NULL_HANDLE ) {
        vk.image_descriptor_pool_count = 0;
        vk.image_descriptor_pool_active = 0;
        return;
    }
    df3::vk_desc_pool_chain_reset(
        vk.image_descriptor_pools,
        vk.image_descriptor_pool_count,
        vk.image_descriptor_pool_active,
        []( VkDescriptorPool pool ) {
            if ( pool != VK_NULL_HANDLE ) {
                VK_CHECK( vkResetDescriptorPool( vk.device, pool, 0 ) );
            }
        },
        []( VkDescriptorPool pool ) {
            if ( pool != VK_NULL_HANDLE ) {
                vkDestroyDescriptorPool( vk.device, pool, nullptr );
            }
        } );
}

void vk_destroy_image_descriptor_pools( void )
{
    if ( vk.device != VK_NULL_HANDLE ) {
        for ( uint32_t i = 0; i < vk.image_descriptor_pool_count; i++ ) {
            if ( vk.image_descriptor_pools[i] != VK_NULL_HANDLE ) {
                vkDestroyDescriptorPool( vk.device, vk.image_descriptor_pools[i], nullptr );
                vk.image_descriptor_pools[i] = VK_NULL_HANDLE;
            }
        }
    }
    vk.image_descriptor_pool_count = 0;
    vk.image_descriptor_pool_active = 0;
}
