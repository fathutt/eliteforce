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
#include "vk_device_pick.h"
#include "vk_screen_graph.h"
#include "vk_open_pass.h"
#include "../../core/profile.h"

void vk_create_sync_primitives( void )
{
    uint32_t i;
    VkSemaphoreCreateInfo desc;

    desc.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;

	// THE TIMELINE, whether the upload queue is on or not: every submission
	// signals it (RG-07). Starts at nought, so nothing is outstanding.
	{
		VkSemaphoreTypeCreateInfo	type;

		Com_Memset( &type, 0, sizeof( type ) );
		type.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
		type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
		type.initialValue = 0;
		desc.pNext = &type;
		VK_CHECK( vkCreateSemaphore( vk.device, &desc, NULL, &vk.timeline ) );
		desc.pNext = NULL;
		VK_SET_OBJECT_NAME( vk.timeline, "queue timeline semaphore", VK_DEBUG_REPORT_OBJECT_TYPE_SEMAPHORE_EXT );
	}
	vk.timelineValue = 0;
	vk.frameValue = 0;
	vk.uploadValue = 0;
	vk.stagingValue = 0;

	// all commands submitted
    for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ )
    {
        desc.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        desc.pNext = NULL;
        desc.flags = 0;

        // swapchain image acquired
        VK_CHECK( vkCreateSemaphore( vk.device, &desc, NULL, &vk.tess[i].image_acquired ) );
		vk.tess[i].submitted = 0;

        vk_debug("Created sync primitives \n");
		//vk.tess[i].waitForFence = qtrue;
        vk.tess[i].waitForFence = qfalse;

        VK_SET_OBJECT_NAME( vk.tess[i].image_acquired, va("image_acquired semaphore %i", i), VK_DEBUG_REPORT_OBJECT_TYPE_SEMAPHORE_EXT );  
    }

}

void vk_destroy_sync_primitives( void )
{
    uint32_t i;

    vk_debug("Destroy Sempahore and Fence\n");

	if ( vk.timeline != VK_NULL_HANDLE ) {
		vkDestroySemaphore( vk.device, vk.timeline, NULL );
		vk.timeline = VK_NULL_HANDLE;
	}
	vk.timelineValue = vk.frameValue = vk.uploadValue = vk.stagingValue = 0;

	// Whatever remained retired on the timeline queue. The device has been
	// waited on by the caller before getting here, so releasing everything
	// unconditionally is safe.
	vk_release_retired_images_all();

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        vkDestroySemaphore(vk.device, vk.tess[i].image_acquired, NULL);
		vk.tess[i].submitted = 0;
        vk.tess[i].waitForFence = qfalse;
        vk.tess[i].swapchain_image_acquired = qfalse;
    } 

}

/*
ONE TIMELINE FOR THE QUEUE - RG-07.

Every submission to vk.queue signals the next value of one timeline semaphore,
vk.timeline, and everything that used to be a fence or a chaining semaphore is
now a number on it:

  was                                   is
  tess[i].rendering_finished_fence      tess[i].submitted - wait until reached
  aux_fence + aux_fence_wait            stagingValue - the staging batch not
                                        yet waited for, 0 when none is
  rendering_finished / rendering_       frameValue and uploadValue - what a
  finished2, image_uploaded /           staging batch and a frame wait for on
  image_uploaded2                       the GPU, as one wait each

What stays binary is what has to: image_acquired, which vkAcquireNextImageKHR
signals, and swapchain_rendering_finished, which vkQueuePresentKHR waits on -
the presentation engine takes no timeline semaphores.

The chaining the binary semaphores did is kept, and made total rather than
conditional. A staging batch or a one-shot waits for the LAST value - so it
follows both the frame that may still read what it overwrites and the earlier
batch it must not overtake, which were two semaphores with two sets of rules
about when each was set and consumed. A frame waits for the last UPLOAD value
only, not for the frame before it, so the GPU is still free to overlap two
frames. Waiting on a value that has already been reached costs nothing, which
is what lets every submission wait unconditionally.
*/
uint64_t vk_queue_submit( VkCommandBuffer commandBuffer,
	const VkSemaphore *binaryWaits, const VkPipelineStageFlags *binaryStages, uint32_t binaryWaitCount,
	const VkSemaphore *binarySignals, uint32_t binarySignalCount,
	uint64_t timelineWait, VkPipelineStageFlags timelineStage )
{
	VkSemaphore				waits[4], signals[4];
	VkPipelineStageFlags	stages[4];
	uint64_t				waitValues[4], signalValues[4];
	uint32_t				waitCount = 0, signalCount = 0, i;
	VkTimelineSemaphoreSubmitInfo	timelineInfo;
	VkSubmitInfo			submitInfo;

	if ( binaryWaitCount > 3 || binarySignalCount > 3 ) {
		Com_Error( ERR_FATAL, "vk_queue_submit: %u binary waits and %u signals, room for three of each",
			binaryWaitCount, binarySignalCount );
	}

	// Binary semaphores take a value slot too, and the value there is ignored.
	for ( i = 0; i < binaryWaitCount; i++ ) {
		waits[waitCount] = binaryWaits[i];
		stages[waitCount] = binaryStages[i];
		waitValues[waitCount++] = 0;
	}
	if ( timelineWait > 0 ) {
		waits[waitCount] = vk.timeline;
		stages[waitCount] = timelineStage;
		waitValues[waitCount++] = timelineWait;
	}
	for ( i = 0; i < binarySignalCount; i++ ) {
		signals[signalCount] = binarySignals[i];
		signalValues[signalCount++] = 0;
	}
	const uint64_t value = ++vk.timelineValue;
	signals[signalCount] = vk.timeline;
	signalValues[signalCount++] = value;

	Com_Memset( &timelineInfo, 0, sizeof( timelineInfo ) );
	timelineInfo.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
	timelineInfo.waitSemaphoreValueCount = waitCount;
	timelineInfo.pWaitSemaphoreValues = waitCount ? waitValues : NULL;
	timelineInfo.signalSemaphoreValueCount = signalCount;
	timelineInfo.pSignalSemaphoreValues = signalValues;

	Com_Memset( &submitInfo, 0, sizeof( submitInfo ) );
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.pNext = &timelineInfo;
	submitInfo.waitSemaphoreCount = waitCount;
	submitInfo.pWaitSemaphores = waitCount ? waits : NULL;
	submitInfo.pWaitDstStageMask = waitCount ? stages : NULL;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;
	submitInfo.signalSemaphoreCount = signalCount;
	submitInfo.pSignalSemaphores = signals;

	VK_CHECK( vkQueueSubmit( vk.queue, 1, &submitInfo, VK_NULL_HANDLE ) );

	return value;
}

/*
Waits on the CPU until the timeline has reached value.

VK_TIMEOUT IS NOT AN ERROR, which is the rule the fence wait in vk_begin_frame
learnt the hard way and every wait here now shares: ten seconds is a long frame
on a graphics card and an ordinary one on a software rasteriser with every
render target on at once. So it waits again, up to a minute, and says so once.
A lost device is reported and not waited on; anything else is fatal, and
onFail - the staging report, where the caller has one - is said first.
*/
qboolean vk_timeline_wait( uint64_t value, const char *where, void ( *onFail )( void ) )
{
	VkSemaphoreWaitInfo	info;
	VkResult			res;
	int					waited = 0;

	if ( value == 0 || vk.timeline == VK_NULL_HANDLE ) {
		return qtrue;
	}

	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
	info.semaphoreCount = 1;
	info.pSemaphores = &vk.timeline;
	info.pValues = &value;

	do {
		res = vkWaitSemaphores( vk.device, &info, 10000000000ULL );
		if ( res != VK_TIMEOUT ) {
			break;
		}
		if ( ++waited == 1 ) {
			static qboolean saidOnce = qfalse;
			if ( !saidOnce ) {
				saidOnce = qtrue;
				CL_RefPrintf( PRINT_WARNING, "Vulkan: a submission has taken more "
					"than ten seconds (%s); still waiting\n", where );
			}
		}
	} while ( waited < 6 );

	if ( res == VK_SUCCESS ) {
		return qtrue;
	}
	if ( onFail ) {
		onFail();
	}
	if ( res == VK_ERROR_DEVICE_LOST ) {
		Com_Error( ERR_FATAL, "Vulkan: vkWaitSemaphores returned %s at %s",
			vk_result_string( res ), where );
	}
	Com_Error( ERR_FATAL, "Vulkan: vkWaitSemaphores returned %s after %i second(s) at %s",
		vk_result_string( res ), waited * 10, where );
	return qfalse;
}


// One row of the scene-pass table.
//
// Six passes share the main framebuffer's attachments - colour, depth
// and, when multisampling is on, the multisampled colour - and differ in
// nothing but their load and store ops. Written out longhand they were six
// copy-paste blocks mutating one attachments[] array in sequence, so what any
// one pass ended up with depended on which block ran before it. That is how
// the shadow pass came to be created inside "if ( bloomActive || dglowActive )"
// and left a null handle in vkCmdBeginRenderPass on every default install: in a
// wall of assignments to shared state, being in the wrong block does not look
// like anything.
//
// The colour attachment is always STORE-d - every one of these passes exists to
// leave a picture behind - so that op is not a column.
typedef struct {
    const char          *name;
    VkAttachmentLoadOp   colorLoad;
    VkAttachmentLoadOp   depthLoad;
    VkAttachmentStoreOp  depthStore;
    VkAttachmentLoadOp   stencilLoad;
    VkAttachmentStoreOp  stencilStore;
    VkAttachmentLoadOp   msaaLoad;
    VkAttachmentStoreOp  msaaStore;
} vkScenePass_t;

// The pass open now on the render graph, NULL when none is. vk_end_render_pass
// ends it.
static vkOpenPass *s_openPass;
static vkOpenPass s_shadowPass;

// THE SCENE'S PASSES, as open passes on the render graph (RG-12): one graph
// each, because each has its own load and store ops, over one set of images
// they hand to each other in the same state every time - the colour buffer
// sampled, the depth and the multisampled colour attachments. What the six
// render passes' initial and final layouts and their external dependencies
// said, the graphs' barriers say now.
static vkOpenPass s_scenePass[SCENE_PASS_COUNT];

static vkScenePass_t vk_scene_pass_ops( vkScenePassId_t id )
{
    // Whether the depth buffer outlives the main pass.
    //
    // Soft particles belong in this list, and finding out why cost a run.
    // Ending a pass whose depth is DONT_CARE throws the depth away. The
    // resolve that follows then reads an empty buffer, every distance comes
    // back as the far plane, every fade evaluates to one, and the picture is
    // exactly the picture with the feature switched off - which is the hardest
    // kind of wrong to notice, because nothing fails and nothing complains.
    // What gave it away was the debug view: the resolved depth read 1.0
    // everywhere, including where an opaque backdrop stood.
    const qboolean keepDepth = ( vk.bloomActive || vk.dglowActive
        || vk.refractionActive || vk.sceneDepthActive ) ? qtrue : qfalse;

    const VkAttachmentStoreOp depthStore = keepDepth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
    const VkAttachmentLoadOp  stencilClear = glConfig.stencilBits ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    const VkAttachmentStoreOp stencilStore = ( keepDepth && glConfig.stencilBits ) ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;

#ifdef USE_BUFFER_CLEAR
    // With multisampling the resolve target is completely overwritten by the
    // resolve itself, so it is the multisampled image that gets cleared.
    const VkAttachmentLoadOp colorClear = vk.msaaActive ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
    const VkAttachmentLoadOp msaaClear = VK_ATTACHMENT_LOAD_OP_CLEAR;
#else
    const VkAttachmentLoadOp colorClear = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    const VkAttachmentLoadOp msaaClear = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
#endif

    const VkAttachmentLoadOp  load = VK_ATTACHMENT_LOAD_OP_LOAD;
    const VkAttachmentLoadOp  clear = VK_ATTACHMENT_LOAD_OP_CLEAR;
    const VkAttachmentStoreOp store = VK_ATTACHMENT_STORE_OP_STORE;
    const VkAttachmentStoreOp drop = VK_ATTACHMENT_STORE_OP_DONT_CARE;

    //       name, colour load, depth load/store, stencil load/store, msaa load/store
    switch ( id ) {
    case SCENE_PASS_MAIN:
        return { "main", colorClear, clear, depthStore, stencilClear, stencilStore, msaaClear, depthStore };
    case SCENE_PASS_REFRACTION:
        return { "refraction extract", load, load, store, load, store, load, store };
    // Soft particles resume the frame here after the depth copy: everything
    // loaded, depth stored, and the ordinary pipelines.
    case SCENE_PASS_POST_DEPTH:
        return { "post depth extract", load, load, store, load, store, load, store };
    case SCENE_PASS_BLOOM_BLEND:
        return { "bloom post blend", load, load, drop, load, drop, load, drop };
    case SCENE_PASS_DGLOW_EXTRACT:
        return { "dglow extract", clear, load, drop, load, drop, clear, drop };
    case SCENE_PASS_DGLOW_BLEND:
    default:
        return { "dglow post blend", load, clear, store, clear, store, load, store };
    }
}

// The images a scene-shaped pass draws into: the single-sample colour it draws
// or resolves into, the multisampled colour when there is one, the depth. The
// scene's own, the screen map's and a cube map face's.
typedef struct {
    const char  *colorName;
    VkImage      color;
    VkImageView  colorView;
    uint32_t     colorLayer;    // with layered: the one layer the view shows
    qboolean     layered;

    const char  *msaaName;
    VkImage      msaa;          // VK_NULL_HANDLE when not multisampled
    VkImageView  msaaView;

    const char  *depthName;
    VkImage      depth;
    VkImageView  depthView;

    qboolean     aliased;       // RG-04 island memory shared with other islands
} vkSceneImages_t;

// The clear colour, by the pass being begun - the table the render passes'
// clear values used to be.
static VkClearValue vk_scene_clear_color( void )
{
    VkClearValue colorClear;
    Com_Memset( &colorClear, 0, sizeof( colorClear ) );
#ifdef USE_BUFFER_CLEAR
    switch ( vk.renderPassIndex ) {
        case RENDER_PASS_MAIN:
            Com_Memcpy( colorClear.color.float32, tr.clearColor, sizeof( vec4_t ) );
            break;
        case RENDER_PASS_DGLOW:
        case RENDER_PASS_REFRACTION:
            colorClear.color.float32[3] = 1.0f;
            break;
        case RENDER_PASS_CUBEMAP:
            colorClear.color.float32[0] = 1.0f;
            colorClear.color.float32[3] = 1.0f;
            break;
        default:
            break;
    }
#endif
    return colorClear;
}

static void vk_begin_open_scene( vkOpenPass &pass, const vkScenePass_t &ops, const vkSceneImages_t &img,
    qboolean clearValues, uint32_t width, uint32_t height )
{
    const VkClearValue colorClear = vk_scene_clear_color();
    const qboolean multisampled = ( img.msaa != VK_NULL_HANDLE ) ? qtrue : qfalse;

    // The single-sample colour: drawn into, or resolved into. Sampled between
    // passes - by the post-processing, by the refraction - and handed on so.
    vkPassAttachment_t scene;
    Com_Memset( &scene, 0, sizeof( scene ) );
    scene.name = img.colorName;
    scene.image = img.color;
    scene.view = img.colorView;
    scene.format = vk.color_format;
    scene.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    scene.baseLayer = img.layered ? img.colorLayer : 0;
    scene.layerCount = img.layered ? 1 : 0;
    scene.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    scene.lastStage = img.aliased ? VK_ISLAND_SRC_STAGES : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    scene.lastAccess = img.aliased ? VK_ISLAND_SRC_ACCESS : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    scene.loadOp = ops.colorLoad;
    scene.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    scene.clear = colorClear;
    scene.outLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    scene.outStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    scene.outAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

    // The multisampled colour, drawn into and resolved down at the end.
    vkPassAttachment_t msaa;
    Com_Memset( &msaa, 0, sizeof( msaa ) );
    if ( multisampled ) {
        msaa.name = img.msaaName;
        msaa.image = img.msaa;
        msaa.view = img.msaaView;
        msaa.format = vk.color_format;
        msaa.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        msaa.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // And the fragment/transfer stages when the glow's attachment shares
        // memory with the other RG-04 islands (vk_attachments.cpp).
        msaa.lastStage = img.aliased ? VK_ISLAND_SRC_STAGES
            : ( VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT );
        msaa.lastAccess = img.aliased ? VK_ISLAND_SRC_ACCESS : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        msaa.loadOp = ops.msaaLoad;
        msaa.storeOp = ops.msaaStore;
        msaa.clear = colorClear;
        msaa.outLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        msaa.outStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        msaa.outAccess = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    }

    // The depth, an attachment before and after.
    vkPassAttachment_t depth;
    Com_Memset( &depth, 0, sizeof( depth ) );
    depth.name = img.depthName;
    depth.image = img.depth;
    depth.view = img.depthView;
    depth.format = vk.depth_format;
    depth.aspect = VK_IMAGE_ASPECT_DEPTH_BIT
        | ( vk_format_has_stencil( vk.depth_format ) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0 );
    depth.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.lastStage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    depth.lastAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    depth.loadOp = ops.depthLoad;
    depth.storeOp = ops.depthStore;
    depth.stencilLoadOp = ops.stencilLoad;
    depth.stencilStoreOp = ops.stencilStore;
    // Reversed depth: nought is the far plane, so a cleared buffer is "nothing
    // drawn yet". Written out rather than left to the zeroed descriptor.
    depth.clear.depthStencil.depth = 0.0f;
    depth.outLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depth.outStage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    depth.outAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    const vkOpenPassDesc_t desc = {
        ops.name, width, height,
        multisampled ? &msaa : &scene, 1,
        &depth,
        multisampled ? &scene : NULL };

    pass.begin( desc, vk.cmd->command_buffer );
    s_openPass = &pass;

    if ( clearValues )
        vk_world.dirty_depth_attachment = 0;
}

static void vk_begin_scene_pass( vkScenePassId_t id, qboolean clearValues, uint32_t width, uint32_t height )
{
    const vkScenePass_t ops = vk_scene_pass_ops( id );
    const qboolean glow = ( id == SCENE_PASS_DGLOW_EXTRACT ) ? qtrue : qfalse;

    vkSceneImages_t img;
    Com_Memset( &img, 0, sizeof( img ) );
    img.colorName = glow ? "glow" : "scene colour";
    img.color = glow ? vk.dglow_image[0] : vk.color_image;
    img.colorView = glow ? vk.dglow_image_view[0] : vk.color_image_view;
    if ( vk.msaaActive ) {
        img.msaaName = glow ? "glow multisampled" : "scene multisampled";
        img.msaa = glow ? vk.dglow_msaa_image : vk.msaa_image;
        img.msaaView = glow ? vk.dglow_msaa_image_view : vk.msaa_image_view;
    }
    img.depthName = "depth";
    img.depth = vk.depth_image;
    img.depthView = vk.depth_image_view;
    img.aliased = glow;

    vk_begin_open_scene( s_scenePass[id], ops, img, clearValues, width, height );
}

// No render passes and no framebuffers are made here any more: every pass draws
// with dynamic rendering on the render graph (RG-12). The prefilter passes of
// the cube map's image-based lighting keep theirs, in vk_cubemap.cpp.

static qboolean vk_find_screenmap_drawsurfs( void )
{
    const void* curCmd = &backEndData->commands.cmds;
    const drawBufferCommand_t* db_cmd;
    const drawSurfsCommand_t* ds_cmd;

    for (;; ) {
        curCmd = PADP(curCmd, sizeof(void*));
        switch (*(const int*)curCmd) {
        case RC_DRAW_BUFFER:
            db_cmd = (const drawBufferCommand_t*)curCmd;
            curCmd = (const void*)(db_cmd + 1);
            break;
        case RC_DRAW_SURFS:
            ds_cmd = (const drawSurfsCommand_t*)curCmd;
            return ds_cmd->refdef.needScreenMap;
        default:
            return qfalse;
        }
    }
}

/*
================
vk_gpu_zone_begin / vk_gpu_zone_end

The card's clock around one pass. See src/render/vulkan/vk_gpu_zones.h for the pool
layout and the rules; nothing is decided here.

BOTH ENDS AT THE BOTTOM OF THE PIPE, which is not what the whole-submission pair
does. That pair asks how long the card took over this buffer, so its begin
belongs at the top. A pass asks how long it took AFTER everything before it had
finished, and a begin at the top of the pipe is written while the previous pass
is still running - so the zone would start counting early and report its
predecessor's tail as its own.
================
*/
void vk_gpu_zone_begin( int zone )
{
	int slot, q;

	if ( vk.timestampPool == VK_NULL_HANDLE || !prof_active ) {
		return;
	}

	slot = VkGpu_StateBegin( &vk.cmd->gpuZones, zone, VK_GPU_ZONE_COUNT,
		VK_GPU_ZONE_SLOTS );
	if ( slot < 0 ) {
		return;
	}

	q = VkGpu_ZoneQuery( vk.cmd_index, zone, slot, 0, VK_GPU_ZONE_COUNT,
		VK_GPU_ZONE_SLOTS );
	if ( q < 0 ) {
		return;
	}

	vkCmdWriteTimestamp( vk.cmd->command_buffer,
		VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.timestampPool, (uint32_t)q );
}

void vk_gpu_zone_end( void )
{
	int slot, zone = -1, q;

	if ( vk.timestampPool == VK_NULL_HANDLE || !prof_active ) {
		return;
	}

	slot = VkGpu_StateEndOpen( &vk.cmd->gpuZones, &zone );
	if ( slot < 0 ) {
		return;
	}

	q = VkGpu_ZoneQuery( vk.cmd_index, zone, slot, 1, VK_GPU_ZONE_COUNT,
		VK_GPU_ZONE_SLOTS );
	if ( q < 0 ) {
		return;
	}

	vkCmdWriteTimestamp( vk.cmd->command_buffer,
		VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.timestampPool, (uint32_t)q );
}

// The screen map's pass: the scene again, smaller, into its own images, with
// its own sample count. Everything cleared on the way in; only the colour kept.
static vkOpenPass s_screenMapPass;

static void vk_begin_screenmap_render_pass( void )
{
    vk.renderPassIndex = RENDER_PASS_SCREENMAP;

    vk.renderWidth = vk.screenMapWidth;
    vk.renderHeight = vk.screenMapHeight;
    vk.renderScaleX = (float)vk.renderWidth / (float)glConfig.vidWidth;
    vk.renderScaleY = (float)vk.renderHeight / (float)glConfig.vidHeight;

    const qboolean msaa = ( (VkSampleCountFlagBits)vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT ) ? qtrue : qfalse;
#ifdef USE_BUFFER_CLEAR
    const VkAttachmentLoadOp colorLoad = msaa ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
    const VkAttachmentLoadOp msaaLoad = VK_ATTACHMENT_LOAD_OP_CLEAR;
#else
    const VkAttachmentLoadOp colorLoad = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    const VkAttachmentLoadOp msaaLoad = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
#endif
    const vkScenePass_t ops = { "screen map", colorLoad,
        VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        msaaLoad, VK_ATTACHMENT_STORE_OP_DONT_CARE };

    vkSceneImages_t img;
    Com_Memset( &img, 0, sizeof( img ) );
    img.colorName = "screen map";
    img.color = vk.screenMap.color_image;
    img.colorView = vk.screenMap.color_image_view;
    if ( msaa ) {
        img.msaaName = "screen map multisampled";
        img.msaa = vk.screenMap.color_image_msaa;
        img.msaaView = vk.screenMap.color_image_view_msaa;
    }
    img.depthName = "screen map depth";
    img.depth = vk.screenMap.depth_image;
    img.depthView = vk.screenMap.depth_image_view;

    vk_begin_open_scene( s_screenMapPass, ops, img, qtrue, vk.renderWidth, vk.renderHeight );
}

#ifdef VK_CUBEMAP
// A cube map face: one layer of the cube's colour image and a single-sample
// depth of its own. One graph per face, because each names its own layer and
// barriers on it leave the other five faces alone.
//
// The load ops are the ones the face's render pass had, which it took from the
// screen map's description - including the colour's: a face is cleared only
// when the screen map is not multisampled. Kept as it was; the sky covers a face.
static vkOpenPass s_cubeFacePass[6];

void vk_begin_cubemap_render_pass( void )
{
    const uint32_t face = (uint32_t)backEnd.viewParms.targetCubeLayer;

    vk.renderPassIndex = RENDER_PASS_CUBEMAP;

    vk.renderWidth = REF_CUBEMAP_SIZE;
    vk.renderHeight = REF_CUBEMAP_SIZE;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

#ifdef USE_BUFFER_CLEAR
    const VkAttachmentLoadOp colorLoad = ( (VkSampleCountFlagBits)vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT )
        ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
#else
    const VkAttachmentLoadOp colorLoad = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
#endif
    const vkScenePass_t ops = { "cube map face", colorLoad,
        VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
        VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE };

    vkSceneImages_t img;
    Com_Memset( &img, 0, sizeof( img ) );
    img.colorName = "cube map face";
    img.color = vk.cubeMap.color_image;
    img.colorView = vk.cubeMap.color_image_view[face + 1];
    img.colorLayer = face;
    img.layered = qtrue;
    img.depthName = "cube map depth";
    img.depth = vk.cubeMap.depth_image;
    img.depthView = vk.cubeMap.depth_image_view;

    vk_begin_open_scene( s_cubeFacePass[face % 6], ops, img, qtrue, REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE );

    Com_Printf( "render cube face %d\n", backEnd.viewParms.targetCubeLayer );
}
#endif

void vk_begin_main_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_MAIN );

    vk.renderPassIndex = RENDER_PASS_MAIN;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_scene_pass( SCENE_PASS_MAIN, qtrue, vk.renderWidth, vk.renderHeight );
}

void vk_begin_post_blend_render_pass( vkScenePassId_t pass, qboolean clearValues )
{
	vk_gpu_zone_begin( VKZ_POST );

    vk.renderPassIndex = RENDER_PASS_POST_BLEND;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_scene_pass( pass, clearValues, vk.renderWidth, vk.renderHeight );
}

/*
=================
vk_begin_shadow_render_pass

The light's own pass: one depth attachment and no colour at all. It draws the
same geometry the depth pre-pass draws, from the light instead of the camera, and
what it wants out is the distance to the nearest thing along each of the light's
rays; a colour attachment would be a second thing to clear, store and never read.

An OPEN PASS ON THE RENDER GRAPH (RG-12): begun here, filled by the surface loop
in tr_backend.cpp, ended by vk_end_render_pass. The map is cleared on the way in -
all six faces of every light together, once, which is why the render area is the
whole atlas - and handed on read-only, where the lit surfaces sample it.
=================
*/
void vk_begin_shadow_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_SHADOW );

    vk.renderPassIndex = RENDER_PASS_SHADOW;

    // Every draw in a face's sweep covers one tile; see get_viewport_rect. The
    // render area is the whole atlas, because beginning the pass is what clears
    // it and all six faces are cleared together, once.
    vk.renderWidth = vk.shadowMap.width;
    vk.renderHeight = vk.shadowMap.height;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vkPassAttachment_t map;
    Com_Memset( &map, 0, sizeof( map ) );
    map.name = "shadow map";
    map.image = vk.shadowMap.depth_image;
    map.view = vk.shadowMap.depth_image_view;
    map.format = vk.shadow_format;
    map.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;

    // Sampled by last frame's lit surfaces, and read-only since.
    map.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    map.lastStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    map.lastAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

    map.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    map.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    map.clear.depthStencil.depth = 0.0f;

    map.outLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    map.outStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    map.outAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

    const vkOpenPassDesc_t desc = { "shadow map", vk.shadowMap.width, vk.shadowMap.height, NULL, 0, &map };
    s_shadowPass.begin( desc, vk.cmd->command_buffer );
    s_openPass = &s_shadowPass;

    // The pass that follows this one is the scene's, at the scene's size, and
    // the dynamic state this pass sets is the map's. Nothing else invalidates
    // it, so without these two the first draw back in the main pass keeps the
    // 1024x1024 viewport it found.
    vk.cmd->depth_range = DEPTH_RANGE_COUNT;
    Com_Memset( &vk.cmd->scissor_rect, 0, sizeof( vk.cmd->scissor_rect ) );
}

void vk_begin_dglow_extract_render_pass( void )
{
    vk.renderPassIndex = RENDER_PASS_DGLOW;

    vk.renderWidth = gls.captureWidth;
    vk.renderHeight = gls.captureHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_scene_pass( SCENE_PASS_DGLOW_EXTRACT, qtrue, vk.renderWidth, vk.renderHeight );
}

#ifdef VK_PBR_BRDFLUT
static void vk_brdflut_draw( VkCommandBuffer cmd )
{
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.brdflut_pipeline );
    vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_brdflut, 0, 1, &vk.brdflut_image_descriptor, 0, NULL );
    vkCmdDraw( cmd, 4, 1, 0, 0 );
}

void vk_create_brfdlut( void )
{
    if ( vk.device == VK_NULL_HANDLE ) {
        return;
    }

    if ( !vk.cubemapActive ) 
    {
        vk.brdflut_image_descriptor = tr.whiteImage->descriptor_set;
        return;
    }

    // Once, into a two-channel image sampled for the rest of the run - on the
    // render graph with dynamic rendering (RG-12). Nothing is kept from before,
    // so it comes in undefined; it leaves sampled.
    VkCommandBuffer command_buffer = vk_begin_command_buffer();

    vkScreenImage_t lut = vk_screen_target( "brdf lut", vk.brdflut_image, vk.brdflut_image_view,
        VK_FORMAT_R16G16_SFLOAT, 512, 512 );
    lut.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    lut.lastStage = VK_PIPELINE_STAGE_2_NONE;
    lut.lastAccess = VK_ACCESS_2_NONE;

    const vkScreenImage_t images[] = { lut };
    const vkScreenStep_t steps[] = {
        { "brdf lut", -1, 0, { 0, 0 }, 0, vk_brdflut_draw },
    };
    const vkScreenDesc_t desc = { "brdf lut", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

    // A graph of its own each time: this runs once per renderer start, and a
    // vid_restart makes the image anew.
    vkScreenGraph graph;
    graph.run( desc, command_buffer );

    vk_end_command_buffer( command_buffer, __func__ );
}
#endif

// THE EXTRACT, on the render graph (RG-10): one transfer step - the copy or
// blit of the scene into level 0 and the mip chain after it. The barriers in
// and out are the graph's; the ones between the levels stay the step's own.
static vkScreenGraph s_refractionGraph;

static void vk_refraction_extract_copy( VkCommandBuffer cmd )
{
	const VkImage srcImage = vk.color_image;
	const VkImage dstImage = vk.refraction_extract_image;

	if ( REFRACTION_EXTRACT_SCALE > 1 ) {
		VkImageBlit region;

		region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.srcSubresource.mipLevel = 0;
		region.srcSubresource.baseArrayLayer = 0;
		region.srcSubresource.layerCount = 1;
		region.srcOffsets[0].x = 0;
		region.srcOffsets[0].y = 0;
		region.srcOffsets[0].z = 0;
		region.srcOffsets[1].x = glConfig.vidWidth;
		region.srcOffsets[1].y = glConfig.vidHeight;
		region.srcOffsets[1].z = 1;
		region.dstSubresource = region.srcSubresource;
		region.dstOffsets[0] = { 0, 0, 0 };
		region.dstOffsets[1] = { gls.captureWidth / REFRACTION_EXTRACT_SCALE, gls.captureHeight / REFRACTION_EXTRACT_SCALE, 1 };

		vkCmdBlitImage( cmd, srcImage,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstImage,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
			&region, VK_FILTER_LINEAR );
	}
	else {
		VkImageCopy region;

		region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.srcSubresource.mipLevel = 0;
		region.srcSubresource.baseArrayLayer = 0;
		region.srcSubresource.layerCount = 1;
		region.srcOffset.x = 0;
		region.srcOffset.y = 0;
		region.srcOffset.z = 0;
		region.dstSubresource = region.srcSubresource;
		region.dstOffset = region.srcOffset;
		region.extent.width = glConfig.vidWidth;
		region.extent.height = glConfig.vidHeight;
		region.extent.depth = 1;

		vkCmdCopyImage(cmd, srcImage, 
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 
			dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, 
			&region);
	}

	// Build the mip chain, each level a filtered halving of the one above. The
	// transitions here are per level and not per image, because level i-1 has to
	// become a transfer source while level i is still a transfer destination.
	{
		uint32_t level;
		int32_t	 w = gls.captureWidth / REFRACTION_EXTRACT_SCALE;
		int32_t	 h = gls.captureHeight / REFRACTION_EXTRACT_SCALE;

		for ( level = 1; level < vk.refraction_extract_mips; level++ )
		{
			const int32_t	nw = MAX( w >> 1, 1 );
			const int32_t	nh = MAX( h >> 1, 1 );
			VkImageBlit		mip;

			vk_record_mip_layout_transition( cmd, dstImage, level - 1,
				VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );

			mip.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
			mip.srcSubresource.mipLevel = level - 1;
			mip.srcSubresource.baseArrayLayer = 0;
			mip.srcSubresource.layerCount = 1;
			mip.srcOffsets[0] = { 0, 0, 0 };
			mip.srcOffsets[1] = { w, h, 1 };
			mip.dstSubresource = mip.srcSubresource;
			mip.dstSubresource.mipLevel = level;
			mip.dstOffsets[0] = { 0, 0, 0 };
			mip.dstOffsets[1] = { nw, nh, 1 };

			vkCmdBlitImage( cmd,
				dstImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				1, &mip, VK_FILTER_LINEAR );

			// Done with it as a source; put it back - the graph\'s barrier
			// after the step expects every level a transfer destination.
			vk_record_mip_layout_transition( cmd, dstImage, level - 1,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

			w = nw;
			h = nh;
		}
	}
}

void vk_refraction_extract( void )
{
	// An island's image (RG-04): nothing in it is wanted, and the memory was
	// last used by some other island's image.
	vkScreenImage_t extract = vk_screen_written( "refraction extract", vk.refraction_extract_image, vk.capture_format,
		gls.captureWidth / REFRACTION_EXTRACT_SCALE, gls.captureHeight / REFRACTION_EXTRACT_SCALE );
	extract.layout = VK_IMAGE_LAYOUT_UNDEFINED;
	extract.lastStage = VK_ISLAND_SRC_STAGES;
	extract.lastAccess = VK_ISLAND_SRC_ACCESS;

	const vkScreenImage_t images[] = {
		vk_screen_source( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
		extract,
	};
	const vkScreenStep_t steps[] = {
		{ "refraction extract", -1, 1, { 0, 0 }, 1, NULL, vk_refraction_extract_copy },
	};
	const vkScreenDesc_t desc = { "refraction extract", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

	s_refractionGraph.run( desc, vk.cmd->command_buffer );
}

void vk_begin_post_refraction_extract_render_pass( void )
{
    vk.renderPassIndex = RENDER_PASS_REFRACTION;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0;

    vk_begin_scene_pass( SCENE_PASS_REFRACTION, qfalse, vk.renderWidth, vk.renderHeight );
}

// The copy of the scene's colour for the liquids, a transfer step on the
// render graph (RG-10); the barriers around it are the graph's.
static vkScreenGraph s_sceneCopyGraph;

static void vk_scene_colour_copy( VkCommandBuffer cmd )
{
	VkImageCopy region;

	region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.srcSubresource.mipLevel = 0;
	region.srcSubresource.baseArrayLayer = 0;
	region.srcSubresource.layerCount = 1;
	region.srcOffset.x = 0;
	region.srcOffset.y = 0;
	region.srcOffset.z = 0;
	region.dstSubresource = region.srcSubresource;
	region.dstOffset = region.srcOffset;
	region.extent.width = glConfig.vidWidth;
	region.extent.height = glConfig.vidHeight;
	region.extent.depth = 1;

	vkCmdCopyImage( cmd,
		vk.color_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		vk.scene_color_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1, &region );
}

// The resolve's draw, on the render graph (RG-12).
static vkScreenGraph s_depthResolveGraph;

static void vk_depth_resolve_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.depth_resolve_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.depth_sample_descriptor, 0, NULL );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

// Make the scene depth readable by the transparent surfaces that come after it.
//
// The copy exists because a fragment may not read the attachment it is being
// tested against, and the transparent surfaces still need that test - so the
// depth buffer cannot simply be handed over as a texture. Soft particles are
// the first consumer; water attenuation and depth of field are the next two.
//
// Ends the main pass, resolves depth into a single-sample R32_SFLOAT image with
// a full-screen draw, and resumes the frame in a pass that loads both colour
// and depth back. One break in the frame, and only when there is something
// transparent to draw - the same price the refraction path already pays.
void vk_depth_resolve( void )
{
	// Both aspects, not just depth. A barrier that names one of the two while
	// the layout is one of the combined DEPTH_STENCIL ones is invalid unless
	// separate depth and stencil layouts have been asked for as a device
	// feature - the validation layer says so 1368 times in one frame, once per
	// transition, which is how this was found.
	const VkImageAspectFlags aspect = VK_IMAGE_ASPECT_DEPTH_BIT
		| ( ( glConfig.stencilBits > 0 ) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0 );

	vk_end_render_pass();


	// The colour of the scene, for whatever is about to refract it. A straight
	// copy and not a resolve: vk.color_image is the single-sample attachment the
	// multisampled one is already resolved into, so there is nothing left to
	// resolve and nothing to hide behind a shader.
	if ( backEnd.needSceneColor && vk.scene_color_image != VK_NULL_HANDLE )
	{
		// An island's image (RG-04), written whole.
		vkScreenImage_t copy = vk_screen_written( "scene colour copy", vk.scene_color_image, vk.color_format,
			glConfig.vidWidth, glConfig.vidHeight );
		copy.layout = VK_IMAGE_LAYOUT_UNDEFINED;
		copy.lastStage = VK_ISLAND_SRC_STAGES;
		copy.lastAccess = VK_ISLAND_SRC_ACCESS;

		const vkScreenImage_t images[] = {
			vk_screen_source( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
			copy,
		};
		const vkScreenStep_t steps[] = {
			{ "scene colour copy", -1, 1, { 0, 0 }, 1, NULL, vk_scene_colour_copy },
		};
		const vkScreenDesc_t desc = { "scene colour copy", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

		// This view has its copy - see liquidPass - only if the graph ran.
		if ( s_sceneCopyGraph.run( desc, vk.cmd->command_buffer ) )
			backEnd.sceneColorReady = qtrue;
	}

	// THE RESOLVE, on the render graph with dynamic rendering (RG-12). The
	// depth attachment becomes a texture for the length of one draw and goes
	// back to being an attachment after it; both barriers are the graph's.
	//
	// The layout it is read in is the depth-specific read-only one rather than
	// the general shader-read one: the image is still a depth image, and
	// drivers are entitled to keep it in a depth-specific arrangement.
	vk.renderPassIndex = RENDER_PASS_POST_BLEND;
	{
		const uint32_t width = vk.sceneDepthActive ? glConfig.vidWidth : 1;
		const uint32_t height = vk.sceneDepthActive ? glConfig.vidHeight : 1;

		vkScreenImage_t depth = vk_screen_written( "depth", vk.depth_image, vk.depth_format, glConfig.vidWidth, glConfig.vidHeight );
		depth.aspect = aspect;
		depth.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		depth.lastStage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
		depth.lastAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		depth.readLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
		depth.outLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		depth.outStage = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
		depth.outAccess = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		const vkScreenImage_t images[] = {
			depth,
			vk_screen_target( "scene depth", vk.scene_depth_image, vk.scene_depth_image_view, VK_FORMAT_R32_SFLOAT, width, height ),
		};
		const vkScreenStep_t steps[] = {
			{ "depth resolve", -1, 1, { 0, 0 }, 1, vk_depth_resolve_draw },
		};
		const vkScreenDesc_t desc = { "depth resolve", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

		// A graph that cannot run leaves the resolved depth as it was: last
		// frame's distances, a smaller fault than a frame with an unended
		// render pass.
		s_depthResolveGraph.run( desc, vk.cmd->command_buffer );
	}

	// Whatever pipeline state the full-screen draw left behind is not the state
	// the surface path expects to find. Same note as vk_bloom.
	vk.cmd->last_pipeline = VK_NULL_HANDLE;

	// And the viewport and scissor cache, which the resolve pipeline set from
	// its own static state. Marking the depth range unknown is how the rest of
	// the backend says "re-issue both", and without it the first surface after
	// the break inherits whatever the full-screen draw was using.
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	// And the record of which descriptor sets are current.
	//
	// The draw above bound set zero against a DIFFERENT pipeline layout, which
	// unbinds every set the surface path had. A draw item only records the sets
	// that were MARKED since the previous item, and vk_update_descriptor marks
	// one only when it CHANGES - so with the cache left alone, the first
	// surfaces after the break record an empty range and go out against nothing
	// at all. That is VUID-vkCmdDrawIndexed-None-08600, and it is the same
	// defect the sky items had; the note in RB_BindDescriptorSets describes it
	// at length and this is the second way into it.
	//
	// Clearing the cache makes the next item mark and bind all of them.
	Com_Memset( &vk.cmd->descriptor_set, 0, sizeof( vk.cmd->descriptor_set ) );

	vk_begin_post_depth_extract_render_pass();
}

void vk_begin_post_depth_extract_render_pass( void )
{
	// Deliberately still RENDER_PASS_MAIN: the pass is compatible with the main
	// one and the surfaces drawn in it are ordinary surfaces, so they want the
	// ordinary pipelines.
	vk.renderPassIndex = RENDER_PASS_MAIN;

	vk.renderWidth = glConfig.vidWidth;
	vk.renderHeight = glConfig.vidHeight;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	vk_begin_scene_pass( SCENE_PASS_POST_DEPTH, qfalse, vk.renderWidth, vk.renderHeight );
}

/*
WHERE A FRAME'S WALL CLOCK GOES DURING A LOAD - LOAD-11.

The loading screen looked like the largest article of a load and it is not one:
131 frames of it cost 384 ms and fourteen cost 325, so the cost is not per
frame at all. Something the load has to do anyway is being waited on inside
re.EndFrame, and whichever frame flushes it is charged.

FIVE PLACES IT COULD BE, and reasoning about which is exactly the mistake this
project has now made three times in two days. So all five are counted:

  staging     vk_flush_staging_buffer at the top of a frame - every texture
              the load uploaded since the last one
  fence       waiting for the previous submission on this command buffer slot
  acquire     vkAcquireNextImageKHR - the swapchain handing back an image
  submit      recording the end of the frame and handing it to the queue
  idle        the vkQueueWaitIdle that RB_SwapBuffers does after every frame
              that drew surfaces
  present     vkQueuePresentKHR

Nanoseconds, because at fourteen frames a load a millisecond clock would put
most of these at nought.
*/
int64_t	vk_frameStagingNs;
int64_t	vk_frameFenceNs;
int64_t	vk_frameAcquireNs;
int64_t	vk_frameSubmitNs;
int64_t	vk_frameIdleNs;
int64_t	vk_framePresentNs;
int		vk_frameCounted;

void vk_frame_cost_report( void )
{
	if ( vk_frameCounted <= 0 ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL, "frame boundary: %i frame(s)\n", vk_frameCounted );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "staging", (int)( vk_frameStagingNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "fence", (int)( vk_frameFenceNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "acquire", (int)( vk_frameAcquireNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "submit", (int)( vk_frameSubmitNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "queue idle", (int)( vk_frameIdleNs / 1000000 ) );
	CL_RefPrintf( PRINT_ALL, "  %-10s %5i ms\n", "present", (int)( vk_framePresentNs / 1000000 ) );

	vk_frameStagingNs = 0;
	vk_frameFenceNs = 0;
	vk_frameAcquireNs = 0;
	vk_frameSubmitNs = 0;
	vk_frameIdleNs = 0;
	vk_framePresentNs = 0;
	vk_frameCounted = 0;
}

void vk_begin_frame( void )
{
	VkCommandBufferBeginInfo begin_info;
	VkResult res;

	// EVERY PICTURE THE PIPELINE STILL OWES, BEFORE A COMMAND BUFFER IS OPEN -
	// LOAD-01.
	//
	// This was in RE_BeginFrame and that was not low enough. The validation
	// layer said so, twice a run, both times right after RmlUi showed a
	// document: a command buffer expecting SHADER_READ_ONLY_OPTIMAL and finding
	// UNDEFINED, which is an image created by the pipeline and sampled before
	// its pixels arrived. Not every frame goes through RE_BeginFrame; every
	// frame goes through here, and here is where the recording actually starts.
	//
	// Before the frame_count test rather than after it: the stereo second eye
	// returns at that line, and a drain that only happens for the first eye is
	// the same defect with a smaller window.
	R_ImagePipeDrain();

	if ( vk.frame_count++ ) // might happen during stereo rendering
		return;

	vk_frameCounted++;

	// A no-op when the queue is off: nothing accumulates in the staging buffer,
	// so its offset is zero and this returns at the first line.
	{
		const int64_t	began = Sys_Nanoseconds();

		vk_flush_staging_buffer( qtrue );

		vk_frameStagingNs += Sys_Nanoseconds() - began;
	}
	vk.cmd = &vk.tess[ vk.cmd_index ];

	// The exposure, read from the slot this frame is about to overwrite. Its
	// fence is waited on immediately below, and reading afterwards is what makes
	// this finished work rather than a race. See vk_tonemap_exposure.
	if ( vk.cmd->waitForFence ) {
		// VK_TIMEOUT IS NOT AN ERROR. It means the work is not finished yet, and
		// the only thing to do about that is wait again.
		//
		// This treated the first timeout as fatal, which is a real difference on
		// a slow device: ten seconds is a long frame on any graphics card and a
		// perfectly ordinary one on a software rasteriser with every render
		// target enabled at once - supersampling multiplies the pixel count, and
		// bloom, glow, cubemaps and soft particles each add a pass over it. This
		// bench killed itself that way twice, in the lane that exists to turn all
		// of them on together, and only under the load of a full run.
		//
		// Waiting longer costs nothing when the frame is quick, and something
		// that really is stuck is caught elsewhere and better: a driver that has
		// lost the device says so with VK_ERROR_DEVICE_LOST, which is handled
		// below, and a process that has stopped answering is what a test
		// harness's own timeout is for.
		//
		// It says so the first time, once per renderer, because a frame that
		// takes over ten seconds is worth knowing about even when it finishes.
		const int64_t	fenceBegan = Sys_Nanoseconds();

		// A timeline value now and not a fence (RG-07): nothing to reset, and
		// the waiting-again rule above lives in vk_timeline_wait for every wait.
		vk.cmd->waitForFence = qfalse;
		vk_timeline_wait( vk.cmd->submitted, "vk_begin_frame" );

		vk_frameFenceNs += Sys_Nanoseconds() - fenceBegan;
    }

	// Release retired images and descriptor sets whose timeline value has been
	// reached by the GPU (FND-70 + FIX-23). Unlike per-slot draining, anything
	// still referenced by the OTHER in-flight frame slot stays parked until
	// vkGetSemaphoreCounterValue reaches its target value.
	vk_release_retired_images();

	// Same point, same reason: the pixel this slot carries was written by that
	// submission, and the fence above is what says it finished.
	vk_tonemap_exposure();

	if ( !WIN_VK_IsMinimized() && !vk.cmd->swapchain_image_acquired && backEnd.viewParms.targetCube == NULL ) {
		qboolean		retry = qfalse;
		const int64_t	acquireBegan = Sys_Nanoseconds();
_retry:
		res = vkAcquireNextImageKHR( vk.device, vk.swapchain, 1 * 1000000000ULL, vk.cmd->image_acquired, VK_NULL_HANDLE, &vk.cmd->swapchain_image_index );
		// Only VK_SUCCESS and VK_SUBOPTIMAL_KHR signal image_acquired and hand
		// over an image index. VK_TIMEOUT / VK_NOT_READY are positive VkResult
		// values that must NOT set swapchain_image_acquired (FND-73).
		switch ( vk_classify_acquire_result( res, vk.cmd->swapchain_image_index, vk.swapchain_image_count, retry != qfalse ) ) {
			case VK_ACQUIRE_OK:
				assert( res == VK_SUCCESS );
				vk.cmd->swapchain_image_acquired = qtrue;
				break;
			case VK_ACQUIRE_SUBOPTIMAL:
				assert( res == VK_SUBOPTIMAL_KHR );
				vk.cmd->swapchain_image_acquired = qtrue;
				vk.swapchain_suboptimal = qtrue;
				break;
			case VK_ACQUIRE_SKIP_FRAME:
				CL_RefPrintf( PRINT_WARNING, "vkAcquireNextImageKHR returned %s; skipping swapchain present for this frame\n",
					vk_result_string( res ) );
				break;
			case VK_ACQUIRE_RETRY_SWAPCHAIN:
				retry = qtrue;
				vk_restart_swapchain( __func__ );
				goto _retry;
			case VK_ACQUIRE_FATAL:
			default:
				if ( res == VK_SUCCESS || res == VK_SUBOPTIMAL_KHR ) {
					Com_Error( ERR_FATAL, "vkAcquireNextImageKHR returned out-of-range image index %u (count %u)",
						vk.cmd->swapchain_image_index, vk.swapchain_image_count );
				} else {
					Com_Error( ERR_FATAL, "vkAcquireNextImageKHR returned %s", vk_result_string( res ) );
				}
				break;
		}

		vk_frameAcquireNs += Sys_Nanoseconds() - acquireBegan;
	}
    
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.pNext = VK_NULL_HANDLE;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    begin_info.pInheritanceInfo = VK_NULL_HANDLE;

    VK_CHECK( vkBeginCommandBuffer( vk.cmd->command_buffer, &begin_info ) );

	// THE CARD'S CLOCK: read the pair this buffer wrote LAST time round, then
	// start a new pair.
	//
	// The order is the whole of it. The fence for this buffer's previous
	// submission was waited on a few lines above, so its two timestamps are
	// finished and readable; the reset that follows throws them away. Reading
	// after the reset returns nothing, and reading without the wait returns
	// whatever the card happens to have written so far - which is a plausible
	// number and a wrong one.
	//
	// The result belongs to a frame NUM_COMMAND_BUFFERS ago and is filed
	// against this one. Over a ring of thousands that shift moves no
	// percentile; see the note on Prof_Add.
	if ( vk.timestampPool != VK_NULL_HANDLE ) {
		const int      perBuffer = VkGpu_QueriesPerBuffer( VK_GPU_ZONE_COUNT,
								VK_GPU_ZONE_SLOTS );
		const uint32_t base = (uint32_t)VkGpu_BlockBase( vk.cmd_index,
								VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );

		if ( vk.cmd->timestampsWritten ) {
			uint64_t stamp[2];

			if ( vkGetQueryPoolResults( vk.device, vk.timestampPool, base, 2,
					sizeof( stamp ), stamp, sizeof( stamp[0] ),
					VK_QUERY_RESULT_64_BIT ) == VK_SUCCESS )
			{
				Prof_Add( JP_GPU, Prof_GpuNanoseconds( stamp[0], stamp[1],
					vk.timestampPeriod, vk.timestampValidBits ) );
			}

			// AND THE PASSES, one Prof_Add per completed entry, so the profile's
			// calls column counts how many times the card entered the pass and
			// its time column sums them.
			//
			// used[] is walked and not the slot array, and that is the guard
			// that matters: it is incremented by the END of a pair, so a pass
			// that was opened and abandoned - an early return between the two -
			// leaves nothing here to read, and vkGetQueryPoolResults on a query
			// nothing wrote is not a small number, it is undefined.
			{
				int zone, slot;

				for ( zone = 0; zone < VK_GPU_ZONE_COUNT; zone++ ) {
					for ( slot = 0; slot < vk.cmd->gpuZones.used[zone]; slot++ ) {
						const int q = VkGpu_ZoneQuery( vk.cmd_index, zone, slot, 0,
							VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );

						if ( q < 0 ) {
							continue;
						}
						if ( vkGetQueryPoolResults( vk.device, vk.timestampPool,
								(uint32_t)q, 2, sizeof( stamp ), stamp,
								sizeof( stamp[0] ), VK_QUERY_RESULT_64_BIT )
							== VK_SUCCESS )
						{
							Prof_Add( vk_gpu_zone_row[zone],
								Prof_GpuNanoseconds( stamp[0], stamp[1],
									vk.timestampPeriod, vk.timestampValidBits ) );
						}
					}
				}
			}

			// A LIMIT THAT SAYS SO. A zone entered more times than it has slots
			// reports a sum smaller than the truth, which reads as a fast pass -
			// so the refusals are named rather than left in the arithmetic.
			if ( vk.cmd->gpuZones.overflow || vk.cmd->gpuZones.nested ) {
				CL_RefPrintf( PRINT_DEVELOPER,
					"gpu zones: %i refused for want of a slot, %i nested\n",
					vk.cmd->gpuZones.overflow, vk.cmd->gpuZones.nested );
			}
		}

		// Marked NOT written here, and set only once the closing timestamp has
		// actually been recorded. vk_resize_geometry_buffer ends the command
		// buffer early and returns, so a flag set at the top would claim a pair
		// that has only one half of it - and the next read would ask for a
		// query nothing ever wrote.
		vk.cmd->timestampsWritten = qfalse;
		VkGpu_StateReset( &vk.cmd->gpuZones, VK_GPU_ZONE_COUNT );

		// THE WHOLE BLOCK IS RESET, not the frame pair alone.
		//
		// AND THE NUMBERS CANNOT POLICE THIS - measured. Resetting only the
		// frame pair leaves the zone queries unreset, and the lane's whole
		// table still came back correct: 99 frames, every percentile climbing,
		// gpu/main entered once a frame and gpu/ao twice. What caught it was
		// the VALIDATION LAYER, 5733 times:
		//
		//     VUID-vkCmdWriteTimestamp-None-00830: query not reset
		//
		// So the guard on this line is the validation layer the lane runs with
		// on, and not the profile. Written down because the obvious assumption
		// - that a stale query would show up as a silly duration - is wrong.
		vkCmdResetQueryPool( vk.cmd->command_buffer, vk.timestampPool, base,
			(uint32_t)perBuffer );
		vkCmdWriteTimestamp( vk.cmd->command_buffer,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, vk.timestampPool, base );
	}

	if ( vk.cmd->swapchain_image_acquired && vk.swapchain_images_inited[ vk.cmd->swapchain_image_index ] == qfalse ) {
		// perform initial swapchain image layout transition
		vk.swapchain_images_inited[ vk.cmd->swapchain_image_index ] = qtrue;
		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.swapchain_images[ vk.cmd->swapchain_image_index ],
			VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, vk.initSwapchainLayout,
			VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0 );
	}

	// Ensure visibility of geometry buffers writes.
	//record_buffer_memory_barrier( vk.cmd->command_buffer, vk.cmd->vertex_buffer, vk.geometry_buffer_size, VK_PIPELINE_STAGE_HOST_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, VK_ACCESS_HOST_WRITE_BIT, VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT );

#if 0
	// add explicit layout transition dependency
	if ( vk.fboActive ) {
		record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
	} else {
		record_image_layout_transition( vk.cmd->command_buffer, vk.swapchain_images[ vk.swapchain_image_index ], VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, 0, 0 );
	}
#endif

#ifdef USE_VK_STATS
    if (vk.cmd->vertex_buffer_offset > vk.stats.vertex_buffer_max) {
        vk.stats.vertex_buffer_max = vk.cmd->vertex_buffer_offset;
    }

    if (vk.stats.push_size > vk.stats.push_size_max) {
        vk.stats.push_size_max = vk.stats.push_size;
    }
#endif

    vk.cmd->last_pipeline = VK_NULL_HANDLE;

    backEnd.screenMapDone = qfalse;

    if (vk_find_screenmap_drawsurfs()) {
        vk_begin_screenmap_render_pass();
    }
    else {
        vk_begin_main_render_pass();
    }

	// dynamic vertex buffer layout 
    vk.cmd->vertex_buffer_offset = 0;
    vk.cmd->indirect_buffer_offset = 0;
    Com_Memset( vk.cmd->buf_offset, 0, sizeof( vk.cmd->buf_offset ) );
    Com_Memset( vk.cmd->vbo_offset, 0, sizeof( vk.cmd->vbo_offset ) );
    vk.cmd->curr_index_buffer = VK_NULL_HANDLE;
    vk.cmd->curr_index_offset = 0;
    vk.cmd->num_indexes = 0;

    Com_Memset(&vk.cmd->descriptor_set, 0, sizeof(vk.cmd->descriptor_set));
    vk.cmd->descriptor_set.start = ~0U;
    //vk.cmd->descriptor_set.end = 0;

#ifdef USE_VK_PBR
    // The physically-based set, forgotten with the rest of the frame's state.
    //
    // It holds POINTERS TO image_t, and an image_t does not outlive a map load:
    // RE_Shutdown( 0, 0 ) destroys the image pool and R_Init builds a new one,
    // so anything remembered across that line is a pointer into freed memory
    // whose ->view reads as a plausible handle to something that is gone. The
    // validation layer calls it "Invalid VkImageView Object" and lavapipe
    // calls it a segmentation fault in a rasteriser thread.
    //
    // It was survivable while only the immediate path pushed this set, because
    // that path pushes on the frame a material sets one and the material is
    // always current. The item path records the pointers now and executes them
    // later, which is what turned a latent stale pointer into a crash.
    //
    // Clearing per frame is the right scope on its own terms as well: a pushed
    // descriptor set has no state between command buffers, so carrying one
    // across a frame boundary was never describing anything real.
    Com_Memset( vk.cmd->pbr_source, 0, sizeof( vk.cmd->pbr_source ) );
    Com_Memset( vk.cmd->pbr_raw, 0, sizeof( vk.cmd->pbr_raw ) );
    Com_Memset( vk.cmd->pbr_raw_set, 0, sizeof( vk.cmd->pbr_raw_set ) );
    vk.cmd->pbr_dirty = qfalse;
#endif

    Com_Memset(&vk.cmd->scissor_rect, 0, sizeof(vk.cmd->scissor_rect));

#ifdef USE_VK_STATS
    // other stats
    vk.stats.push_size = 0;
#endif
}

void vk_end_render_pass( void )
{
    // Every pass in the frame is an open pass on the render graph (RG-12), and
    // ends through its graph, which records the barriers out.
    if ( s_openPass ) {
        vkOpenPass *pass = s_openPass;
        s_openPass = NULL;
        pass->end( vk.cmd->command_buffer );
    }

	// AND THE CARD'S CLOCK FOR THE PASS, closed here because this is the one
	// end every pass goes through. Nothing open is the ordinary case: most
	// passes are not instrumented.
	vk_gpu_zone_end();
}

void vk_release_indirect_buffers( void )
{
    uint32_t i;

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        vk_destroy_buffer_memory(&vk.tess[i].indirect_buffer, &vk.tess[i].indirect_buffer_allocation);
    }
}

void vk_release_geometry_buffers( void )
{
    uint32_t i;

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        vk_destroy_buffer_memory(&vk.tess[i].vertex_buffer, &vk.tess[i].vertex_buffer_allocation);
    }
}

static void vk_resize_geometry_buffer( void )
{
    uint32_t i;

    vk_end_render_pass();

    VK_CHECK(vkEndCommandBuffer(vk.cmd->command_buffer));
    
    //VK_CHECK(vkResetCommandBuffer(vk.cmd->command_buffer, (VkCommandBufferResetFlagBits)1));
    //VK_CHECK(vkResetCommandBuffer(vk.cmd->command_buffer, 0);

    vk_wait_idle();
    vk_release_retired_images_all();

    vk_release_geometry_buffers();

    vk_create_vertex_buffer(vk.geometry_buffer_size_new);

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++)
        vk_update_uniform_descriptor(vk.tess[i].uniform_descriptor, vk.tess[i].vertex_buffer);

    CL_RefPrintf(PRINT_DEVELOPER, "...geometry buffer resized to %iK\n", (int)(vk.geometry_buffer_size / 1024));
}

void vk_wait_idle( void )
{
	// There may be no device to wait on. The engine tears the renderer down
	// through RE_Shutdown on its way out of Com_Error, and one of the errors it
	// gets there is "there is no Vulkan driver" - at which point this used to
	// call through a null function pointer and turn a message into a crash.
	if ( vk.device == VK_NULL_HANDLE )
		return;

	VK_CHECK(vkDeviceWaitIdle(vk.device));
}

void vk_queue_wait_idle( void )
{
	if ( vk.device == VK_NULL_HANDLE )
		return;

	const int64_t	began = Sys_Nanoseconds();

	VK_CHECK( vkQueueWaitIdle( vk.queue ) );

	vk_frameIdleNs += Sys_Nanoseconds() - began;
}

/*
keepPipelines IS THE MAP CHANGE - LOAD-07.

Measured on the 3070, two maps in one process: the second map spent 1282 ms in
the pipeline path, 618 of it inside vkCreateGraphicsPipelines, building 199
pipelines while 315 identical ones had just been destroyed by the loop below.

A pipeline is safe to keep across a map change in a way an image very nearly is
not, and it is worth saying why rather than trusting it:

  Vk_Pipeline_Def IS A VALUE. It has no pointers into map data at all - that is
  the whole reason vk_find_pipeline_ext can compare two of them with memcmp. A
  definition that matched last map matches this one.

  NO PIPELINE IS BUILT AGAINST A RENDER PASS (RG-12). Each names the formats
  of the attachments it draws into, and those change only in the swapchain
  rebuild, which rebuilds the pipelines as well; a map change is not that.

  THE INDEX IS THE HANDLE. A shader holds a uint32_t into vk.pipelines[], and
  shaders are rebuilt every map anyway, so they look their pipelines up again -
  but only because nothing is compacted. Truncating the count, which is what
  this used to do unconditionally, is what made the indices worth nothing.

The descriptor pool is still reset either way; that is the images' problem and
they solve it in R_RestoreKeptImages.
*/
void vk_release_resources_ex( qboolean keepPipelines ) {
    uint32_t i, j;

    vk_wait_idle();

    // Texture memory is owned by VMA now and released with each image, so
    // there is no chunk array to walk here any more.

    vk_clean_staging_buffer();

    // vk_clean_staging_buffer() already released it through VMA.

#ifdef USE_VBO_SS
    vk_clean_surface_sprites();
#endif
#ifdef USE_VBO
	vk_release_vbo();
	vk_release_model_vbo();
#endif
    // vk_destroy_samplers();

    if ( !keepPipelines ) {
        for (i = vk.pipelines_world_base; i < vk.pipelines_count; i++) {
            for (j = 0; j < RENDER_PASS_COUNT; j++) {
                if (vk.pipelines[i].handle[j] != VK_NULL_HANDLE) {
                    vkDestroyPipeline(vk.device, vk.pipelines[i].handle[j], NULL);
                    vk.pipelines[i].handle[j] = VK_NULL_HANDLE;
                    vk.pipeline_create_count--;
                }
            }
            Com_Memset(&vk.pipelines[i], 0, sizeof(vk.pipelines[0]));
        }
        vk.pipelines_count = vk.pipelines_world_base;
    } else {
        CL_RefPrintf( PRINT_ALL, "pipelines: %i kept across the map change\n",
            (int)( vk.pipelines_count - vk.pipelines_world_base ) );
    }

    vk_release_retired_images_all();

    VK_CHECK(vkResetDescriptorPool(vk.device, vk.descriptor_pool, 0));


    Com_Memset(&vk_world, 0, sizeof(vk_world));

    // Reset geometry buffers offsets
    for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ ) {
        vk.tess[i].vertex_buffer_offset = 0;
        vk.tess[i].indirect_buffer_offset = 0;
    }

    Com_Memset(vk.cmd->buf_offset, 0, sizeof(vk.cmd->buf_offset));
    Com_Memset(vk.cmd->vbo_offset, 0, sizeof(vk.cmd->vbo_offset));

    Com_Memset( &vk.stats, 0, sizeof( vk.stats ) );
}

void vk_release_resources( void ) {
    vk_release_resources_ex( qfalse );
}

// The capture's draw: the gamma pass's module, and the gamma pass's push.
static void vk_capture_draw( VkCommandBuffer cmd )
{
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.capture_pipeline );
    vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );

    // THE SAME PUSH AS THE GAMMA PASS, and forgetting it made every
    // screenshot a different picture from the one on the screen.
    //
    // This pass runs the same shader module and shares the same push range
    // as the occlusion pass, which writes nine floats into it. Without a push
    // of its own the shader read whatever was left there - a radius, a step
    // count, anything - as its overbright multiply. Measured before the fix:
    // a retail frame came back at a mean of 28 where the screen showed 91.
    //
    // Every screenshot in this project comes through here, which means every
    // bench frame does.
    const float obScale = backEnd.doneOverbright
        ? 1.0f : (float)( 1 << tr.overbrightBits );

    vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
        VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &obScale );

    vkCmdDraw( cmd, 4, 1, 0, 0 );
}

static vkScreenGraph s_captureGraph;

// The last pass of the frame: the colour buffer through gamma.frag onto the
// swapchain image. The push is the capture's, and for the same reason.
static void vk_gamma_draw( VkCommandBuffer cmd )
{
    vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.gamma_pipeline );
    vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );

    // ONE MULTIPLY, AND ONLY IF THE CURVE DID NOT DO IT.
    //
    // The overbright belongs before a tone curve, so vk_tonemap folds it into
    // the exposure and says so. With no curve there is nothing to be before,
    // and this pass does it exactly as it always did. Both would be the
    // multiply twice; neither would be a picture darker by that factor.
    const float obScale = backEnd.doneOverbright
        ? 1.0f : (float)( 1 << tr.overbrightBits );

    vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
        VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &obScale );

    vkCmdDraw( cmd, 4, 1, 0, 0 );
}

// One per swapchain image. A single graph would see a different image every
// frame and compile every frame; one each compiles once per swapchain.
static vkScreenGraph s_gammaGraph[MAX_SWAPCHAIN_IMAGES];

void vk_end_frame( void )
{
	// Handing the command buffer to the queue. Its own zone and not part of the
	// recording above, because on the neighbouring engine this was the only
	// real stutter in the table - a median of 0.045 ms with a worst frame of
	// 15.5, once per thousand frames, while a texture uploaded.
	DF3_PROFILE_SCOPE( JP_SUBMIT );

	// The submit below counts its semaphores at runtime: with the upload queue
	// off the counts simply never reach two, because the handles it would add
	// stay VK_NULL_HANDLE. This used to be written twice behind a define and
	// only one of the two was ever built, so the other rotted. Quake3e repaired
	// the same rot in 512a2f4c.
	VkSemaphore waits[2], signals[2];
	uint32_t wait_count, signal_count;
	const VkPipelineStageFlags wait_dst_stage_mask[2] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };


    if ( vk.frame_count == 0 )
        return;

    vk.frame_count = 0;
    tr.ss.groups_count = 0;

    if ( vk.geometry_buffer_size_new )
    {
        vk_resize_geometry_buffer();
		// issue: one frame may be lost during video recording
		// solution: re-record all commands again? (might be complicated though)
        return;
    }


    // Whether a render pass is open. The capture and the gamma pass draw on the
    // render graph, which begins and ends its own rendering, so after either
    // there is nothing for the next one - or the end below - to end.
    qboolean passOpen = qtrue;

    {
        vk.cmd->last_pipeline = VK_NULL_HANDLE; // do not restore clobbered descriptors in vk_bloom()

        if ( vk.bloomActive )
            vk_bloom();

        vk_tonemap();
        vk_ao_debug();
        vk_shadowmap_debug();

        if ( backEnd.screenshotMask && vk.capture.image )
        {
            vk_end_render_pass();
            passOpen = qfalse;

            // The frame at the capture's size and in its format, for the
            // read-back in vk_read_pixels - on the render graph, with dynamic
            // rendering (RG-12). Nothing in the capture image is kept from the
            // last screenshot, so it comes in undefined; it leaves ready to be
            // copied out, which happens after the host has waited for this
            // frame.
            vkScreenImage_t capture = vk_screen_target( "capture", vk.capture.image, vk.capture.image_view,
                vk.capture_format, gls.captureWidth, gls.captureHeight );
            capture.layout = VK_IMAGE_LAYOUT_UNDEFINED;
            capture.lastStage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            capture.lastAccess = VK_ACCESS_2_TRANSFER_READ_BIT;
            capture.outLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            capture.outStage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            capture.outAccess = VK_ACCESS_2_TRANSFER_READ_BIT;

            const vkScreenImage_t images[] = {
                vk_screen_written( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
                capture,
            };
            const vkScreenStep_t steps[] = {
                { "capture", -1, 1, { 0, 0 }, 1, vk_capture_draw },
            };
            const vkScreenDesc_t desc = { "capture", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

            s_captureGraph.run( desc, vk.cmd->command_buffer );
        }

        if ( !WIN_VK_IsMinimized() && vk.cmd->swapchain_image_acquired && backEnd.viewParms.targetCube == NULL ) {
            if ( passOpen ) {
                vk_end_render_pass();
            }
            passOpen = qfalse;

            // ONTO THE SWAPCHAIN IMAGE, on the render graph with dynamic
            // rendering (RG-12). It comes in undefined - every pixel the
            // viewport covers is drawn and the letterbox beside it never was
            // kept - and after the acquire, whose semaphore the submit waits
            // on at the colour output stage: the first barrier starts at that
            // stage, which is what chains it to the wait. It leaves ready to
            // present.
            const uint32_t index = vk.cmd->swapchain_image_index;

            vkScreenImage_t target = vk_screen_target( "swapchain image", vk.swapchain_images[index],
                vk.swapchain_image_views[index], vk.present_format.format, gls.windowWidth, gls.windowHeight );
            target.layout = VK_IMAGE_LAYOUT_UNDEFINED;
            target.lastStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            target.lastAccess = VK_ACCESS_2_NONE;
            target.outLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            target.outStage = VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT;
            target.outAccess = VK_ACCESS_2_NONE;

            const vkScreenImage_t images[] = {
                vk_screen_written( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
                target,
            };
            const vkScreenStep_t steps[] = {
                { "gamma", -1, 1, { 0, 0 }, 1, vk_gamma_draw },
            };
            const vkScreenDesc_t desc = { "gamma", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

            s_gammaGraph[index].run( desc, vk.cmd->command_buffer );
        }
    }

    if ( passOpen ) {
        vk_end_render_pass();
    }

	// The bottom of the pipe, so it is written after everything this submission
	// asked the card to do has actually finished - not after the last command
	// was recorded, which is what TOP_OF_PIPE would mean here and would measure
	// the recording rather than the work.
	if ( vk.timestampPool != VK_NULL_HANDLE ) {
		// The frame pair's second half, in THIS buffer's block. It was written
		// at cmd_index * 2 + 1 - the layout from before the zones - which is the
		// right query for buffer 0 and, for buffer 1, a query inside buffer 0's
		// zone slots; buffer 1's own end stayed reset, its read came back not
		// ready, and every second frame had no gpu time at all (smokeprofile:
		// "gpu" entered 0.49 times a frame).
		vkCmdWriteTimestamp( vk.cmd->command_buffer,
			VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.timestampPool,
			(uint32_t)VkGpu_FrameQuery( vk.cmd_index, 1, VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) );

		vk.cmd->timestampsWritten = qtrue;
	}

    VK_CHECK( vkEndCommandBuffer( vk.cmd->command_buffer ) );

    // The binary pair only where there is a swapchain image to hand over: the
    // acquire signalled image_acquired, and present waits for
    // swapchain_rendering_finished. Everything else is the timeline (RG-07):
    // this frame waits for the last upload, and signals the value its slot is
    // waited on by. A cubemap face and a minimised window draw with neither.
    wait_count = 0;
    signal_count = 0;
    {
        qboolean toSwapchain = (qboolean)( !WIN_VK_IsMinimized() && vk.cmd->swapchain_image_acquired );
#ifdef VK_CUBEMAP
        if ( backEnd.viewParms.targetCube != NULL )
            toSwapchain = qfalse;
#endif
        if ( toSwapchain )
        {
            waits[wait_count++] = vk.cmd->image_acquired;
            signals[signal_count++] = vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ];
        }
    }

    {
        const int64_t   submitBegan = Sys_Nanoseconds();

        vk.cmd->submitted = vk_queue_submit( vk.cmd->command_buffer,
            waits, wait_dst_stage_mask, wait_count, signals, signal_count,
            vk.uploadValue, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );
        vk.frameValue = vk.cmd->submitted;
        vk_stamp_retired_images( vk.frameValue );

        vk_frameSubmitNs += Sys_Nanoseconds() - submitBegan;
    }
    vk.cmd->waitForFence = qtrue;

    // presentation may take undefined time to complete, we can't measure it in a reliable way
    backEnd.pc.msec = Sys_Milliseconds2() - backEnd.pc.msec;

    vk.renderPassIndex = RENDER_PASS_MAIN;
}

void vk_present_frame( void )
{
	// Waiting for the swapchain. This is where a frame-rate limit that is not
	// com_maxfps shows up - vsync, or a driver deciding to block.
	DF3_PROFILE_SCOPE( JP_PRESENT );

	VkPresentInfoKHR present_info;
	VkResult res;

#ifdef VK_CUBEMAP
    if ( backEnd.viewParms.targetCube != nullptr )
        return;
#endif

	if ( WIN_VK_IsMinimized() || !vk.cmd->swapchain_image_acquired )
		return;

	if ( !vk.cmd->waitForFence ) {
		// nothing has been submitted this frame due to geometry buffer overflow?
		return;
	}

	present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present_info.pNext = NULL;
	present_info.waitSemaphoreCount = 1;
	present_info.pWaitSemaphores = &vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ];
	present_info.swapchainCount = 1;
	present_info.pSwapchains = &vk.swapchain;
	present_info.pImageIndices = &vk.cmd->swapchain_image_index;
	present_info.pResults = NULL;

    vk.cmd->swapchain_image_acquired = qfalse;

	{
		const int64_t	presentBegan = Sys_Nanoseconds();

		res = vkQueuePresentKHR( vk.queue, &present_info );

		vk_framePresentNs += Sys_Nanoseconds() - presentBegan;
	}
	switch ( res ) {
		case VK_SUCCESS:
			if ( vk.swapchain_suboptimal ) {
				vk.swapchain_suboptimal = qfalse;
				vk_restart_swapchain( __func__ );
			}
			break;
		case VK_SUBOPTIMAL_KHR:
		case VK_ERROR_OUT_OF_DATE_KHR:
			// swapchain re-creation needed
			vk.swapchain_suboptimal = qfalse;
			vk_restart_swapchain( __func__ );
			break;
		case VK_ERROR_DEVICE_LOST:
			Com_Error( ERR_FATAL, "Vulkan: vkQueuePresentKHR returned %s", vk_result_string( res ) );
			break;
		default:
			// or we don't
			Com_Error( ERR_FATAL, "vkQueuePresentKHR returned %s", vk_result_string( res ) );
	}

	// pickup next command buffer for rendering
	vk.cmd_index++;
	vk.cmd_index %= NUM_COMMAND_BUFFERS;
	vk.cmd = &vk.tess[ vk.cmd_index ];
}

static qboolean is_bgr( VkFormat format ) {
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SNORM:
    case VK_FORMAT_B8G8R8A8_UINT:
    case VK_FORMAT_B8G8R8A8_SINT:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
        return qtrue;
    default:
        return qfalse;
    }
}

void vk_read_pixels( byte *buffer, uint32_t width, uint32_t height )
{
    VkCommandBuffer command_buffer;
    VkDeviceMemory memory;
    VkMemoryRequirements memory_requirements;
    VkMemoryPropertyFlags memory_reqs;
    VkMemoryPropertyFlags memory_flags;
    VkMemoryAllocateInfo alloc_info;
    VkImageSubresource subresource;
    VkSubresourceLayout layout;
    VkImageCreateInfo desc;
    VkImage srcImage;
    VkImageLayout srcImageLayout;
    VkImage dstImage;
    byte *buffer_ptr;
    byte *data;
    uint32_t pixel_width;
    uint32_t i, n;
    qboolean invalidate_ptr;

    if ( vk.device == VK_NULL_HANDLE || !vk.cmd ) {
        if ( buffer && width && height ) {
            Com_Memset( buffer, 0, (size_t)width * (size_t)height * 3 );
        }
        return;
    }

    vk_timeline_wait( vk.cmd->submitted, "vk_read_pixels" );

    {
        if (vk.capture.image) {
            // dedicated capture buffer
            srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            srcImage = vk.capture.image;
        }
        else {
            srcImageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            srcImage = vk.color_image;
        }
    }

    Com_Memset(&desc, 0, sizeof(desc));

    // Create image in host visible memory to serve as a destination for framebuffer pixels.
    desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.imageType = VK_IMAGE_TYPE_2D;
    desc.format = vk.capture_format;
    desc.extent.width = width;
    desc.extent.height = height;
    desc.extent.depth = 1;
    desc.mipLevels = 1;
    desc.arrayLayers = 1;
    desc.samples = VK_SAMPLE_COUNT_1_BIT;
    desc.tiling = VK_IMAGE_TILING_LINEAR;
    desc.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    desc.queueFamilyIndexCount = 0;
    desc.pQueueFamilyIndices = NULL;
    desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VK_CHECK(vkCreateImage(vk.device, &desc, NULL, &dstImage));

    vkGetImageMemoryRequirements(vk.device, dstImage, &memory_requirements);

    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.pNext = NULL;
    alloc_info.allocationSize = memory_requirements.size;

    // host_cached bit is desirable for fast reads
    memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
    if (alloc_info.memoryTypeIndex == ~0) {
        // try less explicit flags, without host_coherent
        memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
        if (alloc_info.memoryTypeIndex == ~0U) {
            // slowest case
            memory_reqs = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            alloc_info.memoryTypeIndex = vk_find_memory_type_lazy(memory_requirements.memoryTypeBits, memory_reqs, &memory_flags);
            if (alloc_info.memoryTypeIndex == ~0U) {
                Com_Error(ERR_FATAL, "%s(): failed to find matching memory type for image capture", __func__);
            }
        }
    }

    if (memory_flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) {
        invalidate_ptr = qfalse;
    }
    else {
        // according to specification - must be performed if host_coherent is not set
        invalidate_ptr = qtrue;
    }

    VK_ALLOCATE_MEMORY_CHECK(vk.device, &alloc_info, &memory, "read pixels");
    VK_CHECK( vkBindImageMemory( vk.device, dstImage, memory, 0 ) );

    command_buffer = vk_begin_command_buffer();

    if (srcImageLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        vk_record_image_layout_transition( command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
            srcImageLayout,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            0, 0);
    }

    vk_record_image_layout_transition( command_buffer, dstImage, VK_IMAGE_ASPECT_COLOR_BIT,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );

    // end_command_buffer( command_buffer );

    // command_buffer = begin_command_buffer();

    if (vk.blitEnabled) {
        VkImageBlit region;

        region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.srcSubresource.mipLevel = 0;
        region.srcSubresource.baseArrayLayer = 0;
        region.srcSubresource.layerCount = 1;
        region.srcOffsets[0].x = 0;
        region.srcOffsets[0].y = 0;
        region.srcOffsets[0].z = 0;
        region.srcOffsets[1].x = width;
        region.srcOffsets[1].y = height;
        region.srcOffsets[1].z = 1;
        region.dstSubresource = region.srcSubresource;
        region.dstOffsets[0] = region.srcOffsets[0];
        region.dstOffsets[1] = region.srcOffsets[1];

        vkCmdBlitImage(command_buffer, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);

    }
    else {
        VkImageCopy region;

        region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.srcSubresource.mipLevel = 0;
        region.srcSubresource.baseArrayLayer = 0;
        region.srcSubresource.layerCount = 1;
        region.srcOffset.x = 0;
        region.srcOffset.y = 0;
        region.srcOffset.z = 0;
        region.dstSubresource = region.srcSubresource;
        region.dstOffset = region.srcOffset;
        region.extent.width = width;
        region.extent.height = height;
        region.extent.depth = 1;

        vkCmdCopyImage(command_buffer, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    }

    vk_end_command_buffer( command_buffer, __func__ );

    // Copy data from destination image to memory buffer.
    subresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    subresource.mipLevel = 0;
    subresource.arrayLayer = 0;

    vkGetImageSubresourceLayout(vk.device, dstImage, &subresource, &layout);

    VK_CHECK(vkMapMemory(vk.device, memory, 0, VK_WHOLE_SIZE, 0, (void**)&data));

    if (invalidate_ptr)
    {
        VkMappedMemoryRange range;
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.pNext = NULL;
        range.memory = memory;
        range.size = VK_WHOLE_SIZE;
        range.offset = 0;
        vkInvalidateMappedMemoryRanges(vk.device, 1, &range);
    }

    data += layout.offset;

    switch (vk.capture_format) {
        case VK_FORMAT_B4G4R4A4_UNORM_PACK16: pixel_width = 2; break;
        case VK_FORMAT_R16G16B16A16_UNORM: pixel_width = 8; break;
        default: pixel_width = 4; break;
    }

    buffer_ptr = buffer + width * (height - 1) * 3;
    for (i = 0; i < height; i++) {
        switch (pixel_width) {
        case 2: {
            uint16_t* src = (uint16_t*)data;
            for (n = 0; n < width; n++) {
                buffer_ptr[n * 3 + 0] = ((src[n] >> 12) & 0xF) << 4;
                buffer_ptr[n * 3 + 1] = ((src[n] >> 8) & 0xF) << 4;
                buffer_ptr[n * 3 + 2] = ((src[n] >> 4) & 0xF) << 4;
            }
        } break;

        case 4: {
            for (n = 0; n < width; n++) {
                Com_Memcpy(&buffer_ptr[n * 3], &data[n * 4], 3);
                //buffer_ptr[n*3+0] = data[n*4+0];
                //buffer_ptr[n*3+1] = data[n*4+1];
                //buffer_ptr[n*3+2] = data[n*4+2];
            }
        } break;

        case 8: {
            const uint16_t* src = (uint16_t*)data;
            for (n = 0; n < width; n++) {
                buffer_ptr[n * 3 + 0] = src[n * 4 + 0] >> 8;
                buffer_ptr[n * 3 + 1] = src[n * 4 + 1] >> 8;
                buffer_ptr[n * 3 + 2] = src[n * 4 + 2] >> 8;
            }
        } break;
        }
        buffer_ptr -= width * 3;
        data += layout.rowPitch;
    }

    if (is_bgr(vk.capture_format)) {
        buffer_ptr = buffer;
        for (i = 0; i < width * height; i++) {
            byte tmp = buffer_ptr[0];
            buffer_ptr[0] = buffer_ptr[2];
            buffer_ptr[2] = tmp;
            buffer_ptr += 3;
        }
    }

    vkDestroyImage( vk.device, dstImage, VK_NULL_HANDLE );
    VK_FREE_MEMORY( vk.device, memory );

    // restore previous layout
    if ( srcImageLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ) {
        command_buffer = vk_begin_command_buffer();

        vk_record_image_layout_transition( command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            srcImageLayout, 0, 0 );

        vk_end_command_buffer( command_buffer, "restore layout" );
    }
}