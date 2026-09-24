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
#include "../../core/profile.h"

void vk_create_sync_primitives( void )
{
    uint32_t i;
    VkFenceCreateInfo fence_desc;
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

    for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
        // Whatever each slot was still holding on to. vk_delete_textures walks
        // tr.images and these are not in it any more - they were taken out of
        // their image_t when they were replaced - so without this they are the
        // one kind of object that survives RE_Shutdown, which is precisely the
        // kind of thing that faults inside vkDestroyDevice. The device has been
        // waited on by the caller before it gets here.
        vk_release_retired_images( &vk.tess[i] );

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
	if ( res == VK_ERROR_DEVICE_LOST ) {
		CL_RefPrintf( PRINT_WARNING, "Vulkan: vkWaitSemaphores returned %s at %s\n",
			vk_result_string( res ), where );
		return qfalse;
	}
	if ( onFail ) {
		onFail();
	}
	Com_Error( ERR_FATAL, "Vulkan: vkWaitSemaphores returned %s after %i second(s) at %s",
		vk_result_string( res ), waited * 10, where );
	return qfalse;
}


// One row of the scene-pass table.
//
// Six render passes share the main framebuffer's attachments - colour, depth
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
    VkRenderPass        *dst;
    const char          *name;
    qboolean             enabled;
    VkAttachmentLoadOp   colorLoad;
    VkAttachmentLoadOp   depthLoad;
    VkAttachmentStoreOp  depthStore;
    VkAttachmentLoadOp   stencilLoad;
    VkAttachmentStoreOp  stencilStore;
    VkAttachmentLoadOp   msaaLoad;
    VkAttachmentStoreOp  msaaStore;
} vkScenePass_t;

// One row of the colour-pass table: a single colour attachment, no depth, one
// full-screen draw that covers it. Everything post-processing does.
//
// Always one sample, always STORE-d, never any stencil. What differs is the
// format, whether the previous contents are worth loading, and the layouts the
// image is handed over in.
typedef struct {
    VkRenderPass        *dst;
    const char          *name;
    qboolean             enabled;
    VkFormat             format;
    VkAttachmentLoadOp   loadOp;
    VkImageLayout        initialLayout;
    VkImageLayout        finalLayout;
    const VkSubpassDependency *deps;
    uint32_t             depCount;
} vkColorPass_t;

static void vk_create_scene_pass( const vkScenePass_t *p, const VkSubpassDependency *deps )
{
    VkAttachmentDescription attachments[3];
    VkAttachmentReference   color_ref, depth_ref, resolve_ref;
    VkSubpassDescription    subpass;
    VkRenderPassCreateInfo  desc;

    // resolve/colour buffer
    attachments[0].flags = 0;
    attachments[0].format = vk.color_format;
    attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[0].loadOp = p->colorLoad;
    attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[0].initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    // depth buffer
    attachments[1].flags = 0;
    attachments[1].format = vk.depth_format;
    attachments[1].samples = (VkSampleCountFlagBits)vkSamples;
    attachments[1].loadOp = p->depthLoad;
    attachments[1].storeOp = p->depthStore;
    attachments[1].stencilLoadOp = p->stencilLoad;
    attachments[1].stencilStoreOp = p->stencilStore;
    attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    // multisampled colour, which the pass renders into and resolves down
    attachments[2].flags = 0;
    attachments[2].format = vk.color_format;
    attachments[2].samples = (VkSampleCountFlagBits)vkSamples;
    attachments[2].loadOp = p->msaaLoad;
    attachments[2].storeOp = p->msaaStore;
    attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachments[2].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachments[2].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    color_ref.attachment = vk.msaaActive ? 2 : 0;
    color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    resolve_ref.attachment = 0;
    resolve_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    depth_ref.attachment = 1;
    depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    Com_Memset( &subpass, 0, sizeof( subpass ) );
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_ref;
    subpass.pDepthStencilAttachment = &depth_ref;
    if ( vk.msaaActive )
        subpass.pResolveAttachments = &resolve_ref;

    Com_Memset( &desc, 0, sizeof( desc ) );
    desc.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    desc.pAttachments = attachments;
    desc.attachmentCount = vk.msaaActive ? 3 : 2;
    desc.pSubpasses = &subpass;
    desc.subpassCount = 1;
    desc.pDependencies = deps;
    desc.dependencyCount = 2;

    VK_CHECK( vkCreateRenderPass( vk.device, &desc, NULL, p->dst ) );
    VK_SET_OBJECT_NAME( *p->dst, va( "render pass - %s", p->name ), VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT );
}

static void vk_create_color_pass( const vkColorPass_t *p )
{
    VkAttachmentDescription attachment;
    VkAttachmentReference   ref;
    VkSubpassDescription    subpass;
    VkRenderPassCreateInfo  desc;

    attachment.flags = 0;
    attachment.format = p->format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = p->loadOp;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = p->initialLayout;
    attachment.finalLayout = p->finalLayout;

    ref.attachment = 0;
    ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    Com_Memset( &subpass, 0, sizeof( subpass ) );
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;

    Com_Memset( &desc, 0, sizeof( desc ) );
    desc.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    desc.pAttachments = &attachment;
    desc.attachmentCount = 1;
    desc.pSubpasses = &subpass;
    desc.subpassCount = 1;
    desc.pDependencies = p->deps;
    desc.dependencyCount = p->depCount;

    VK_CHECK( vkCreateRenderPass( vk.device, &desc, NULL, p->dst ) );
    VK_SET_OBJECT_NAME( *p->dst, va( "render pass - %s", p->name ), VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT );
}

void vk_create_render_passes( void )
{
    uint32_t i;

    // What every pass here waits on and what waits on it: the previous frame's
    // sampling of this image has to be finished before it is written again, and
    // the writing has to be finished before anything samples it. By region,
    // because a tiler only needs the tile it is on.
    VkSubpassDependency sceneDeps[2];
    // The one the gamma pass wants instead. Its target is a swapchain image, so
    // there is nothing to wait for on the way in beyond the acquire.
    VkSubpassDependency presentDep;

    Com_Memset( sceneDeps, 0, sizeof( sceneDeps ) );
    Com_Memset( &presentDep, 0, sizeof( presentDep ) );

    sceneDeps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    sceneDeps[0].dstSubpass = 0;
    sceneDeps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    sceneDeps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    sceneDeps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    sceneDeps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    sceneDeps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

    sceneDeps[1].srcSubpass = 0;
    sceneDeps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    sceneDeps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    sceneDeps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    sceneDeps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    sceneDeps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    sceneDeps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

    presentDep.srcSubpass = VK_SUBPASS_EXTERNAL;
    presentDep.dstSubpass = 0;
    presentDep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    presentDep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    presentDep.srcAccessMask = 0;
    presentDep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    presentDep.dependencyFlags = 0;

    // Whether the depth buffer outlives the main pass.
    //
    // Soft particles belong in this list, and finding out why cost a run.
    // Ending a render pass whose depth is DONT_CARE throws the depth away. The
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

    const vkScenePass_t scenePasses[] = {
        // dst, name, enabled,
        //   colour load, depth load/store, stencil load/store, msaa load/store
        {   &vk.render_pass.main, "main", qtrue,
            colorClear,
            VK_ATTACHMENT_LOAD_OP_CLEAR, depthStore,
            stencilClear, stencilStore,
            msaaClear, depthStore },

        {   &vk.render_pass.refraction.extract, "refraction extract", qtrue,
            VK_ATTACHMENT_LOAD_OP_LOAD,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE },

        // Soft particles resume the frame here after the depth copy. The
        // description is the refraction extract's - everything loaded, depth
        // stored - so this pass is compatible with the main one and reuses both
        // its framebuffer and its pipelines.
        {   &vk.render_pass.post_depth, "post depth extract", qtrue,
            VK_ATTACHMENT_LOAD_OP_LOAD,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE },

        {   &vk.render_pass.bloom.blend, "bloom post blend", vk.bloomActive,
            VK_ATTACHMENT_LOAD_OP_LOAD,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE },

        {   &vk.render_pass.dglow.extract, "dglow extract", vk.dglowActive,
            VK_ATTACHMENT_LOAD_OP_CLEAR,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE,
            VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE },

        {   &vk.render_pass.dglow.blend, "dglow post blend", vk.dglowActive,
            VK_ATTACHMENT_LOAD_OP_LOAD,
            VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
            VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE },
    };

    for ( i = 0; i < ARRAY_LEN( scenePasses ); i++ ) {
        if ( scenePasses[i].enabled )
            vk_create_scene_pass( &scenePasses[i], sceneDeps );
    }

    const vkColorPass_t colorPasses[] = {
        // The depth resolve turns the depth attachment into a sampled
        // single-sample image. Created unconditionally: the target is one pixel
        // across when soft particles are off, so this costs a handle, and making
        // it conditional would mean a framebuffer referring to a null render
        // pass on every machine with the cvar at zero - which is exactly the way
        // this was first written and exactly what the validation layer said
        // about it.
        {   &vk.render_pass.depth_resolve, "depth resolve", qtrue,
            VK_FORMAT_R32_SFLOAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            sceneDeps, 2 },

        // The tone map's own target, at full resolution and in vk.color_format,
        // because the scene is on its way to a curve rather than to a blur:
        // eight bits here would throw away the range the curve exists to
        // compress, one pass before the compression.
        {   &vk.render_pass.tonemap, "tone map", vk.tonemapActive,
            vk.color_format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            sceneDeps, 2 },

        // The occlusion term, between the opaque surfaces and the transparent
        // ones. Two channels of half floats; see the note beside vk.ao.
        {   &vk.render_pass.ao, "ambient occlusion", vk.aoActive,
            VK_FORMAT_R16G16_SFLOAT, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            sceneDeps, 2 },

        {   &vk.render_pass.bloom.extract, "bloom_extract", vk.bloomActive,
            vk.bloom_format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            sceneDeps, 2 },

        // Straight to a transfer, this one: it is read back rather than sampled.
        {   &vk.render_pass.capture, "capture", vk.capture.image ? qtrue : qfalse,
            vk.capture_format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            sceneDeps, 2 },

        // The last pass of the frame, and the only one that writes a swapchain
        // image - hence the layouts, and hence the single dependency.
        {   &vk.render_pass.gamma, "gamma", qtrue,
            vk.present_format.format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, vk.initSwapchainLayout,
            &presentDep, 1 },
    };

    for ( i = 0; i < ARRAY_LEN( colorPasses ); i++ ) {
        if ( colorPasses[i].enabled )
            vk_create_color_pass( &colorPasses[i] );
    }

    // The blur chains: the same description over and over, one handle per step,
    // differing only in which image they will be pointed at.
    if ( vk.bloomActive ) {
        for ( i = 0; i < ARRAY_LEN( vk.render_pass.bloom.blur ); i++ ) {
            const vkColorPass_t blur = {
                &vk.render_pass.bloom.blur[i], va( "bloom blur %i", i ), qtrue,
                vk.bloom_format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                sceneDeps, 2 };
            vk_create_color_pass( &blur );
        }
    }

    if ( vk.dglowActive ) {
        for ( i = 0; i < ARRAY_LEN( vk.render_pass.dglow.blur ); i++ ) {
            const vkColorPass_t blur = {
                &vk.render_pass.dglow.blur[i], va( "dglow blur %i", i ), qtrue,
                vk.color_format, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                sceneDeps, 2 };
            vk_create_color_pass( &blur );
        }
    }

    // The shadow map pass: one depth attachment and no colour at all.
    //
    // That is the whole of it, and it is worth saying why nothing else is
    // needed. The pass draws the same geometry the depth pre-pass draws, from
    // the light instead of the camera, and what it wants out is the distance to
    // the nearest thing along each of the light's rays. A colour attachment
    // would be a second thing to clear, store and never read.
    //
    // It clears on entry and stores on exit, and it leaves the image in
    // DEPTH_STENCIL_READ_ONLY_OPTIMAL - which is where the attachment was
    // created, so between one light's pass and the next there is no transition
    // to make.
    if ( vk.shadowMapActive )
    {
        VkAttachmentDescription shadow_attachment;
        VkAttachmentReference   shadow_ref;
        VkSubpassDescription    shadow_subpass;
        VkRenderPassCreateInfo  shadow_desc;
        VkSubpassDependency     shadow_deps[2];

        shadow_attachment.flags = 0;
        shadow_attachment.format = vk.shadow_format;
        shadow_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        shadow_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        shadow_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        shadow_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        shadow_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        shadow_attachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        shadow_attachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        shadow_ref.attachment = 0;
        shadow_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        Com_Memset( &shadow_subpass, 0, sizeof( shadow_subpass ) );
        shadow_subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        shadow_subpass.pDepthStencilAttachment = &shadow_ref;

        // Both directions, because this image is read by the pass before and
        // the pass after: whoever sampled it last has to be finished before the
        // depth writes start, and the depth writes have to be finished before
        // anybody samples it again. Same shape as sceneDeps, in depth stages
        // rather than colour ones.
        shadow_deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        shadow_deps[0].dstSubpass = 0;
        shadow_deps[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        shadow_deps[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        shadow_deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        shadow_deps[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadow_deps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        shadow_deps[1].srcSubpass = 0;
        shadow_deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        shadow_deps[1].srcStageMask = VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        shadow_deps[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        shadow_deps[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadow_deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        shadow_deps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        Com_Memset( &shadow_desc, 0, sizeof( shadow_desc ) );
        shadow_desc.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        shadow_desc.attachmentCount = 1;
        shadow_desc.pAttachments = &shadow_attachment;
        shadow_desc.subpassCount = 1;
        shadow_desc.pSubpasses = &shadow_subpass;
        shadow_desc.dependencyCount = 2;
        shadow_desc.pDependencies = shadow_deps;

        VK_CHECK( vkCreateRenderPass( vk.device, &shadow_desc, NULL, &vk.render_pass.shadow ) );
        VK_SET_OBJECT_NAME( vk.render_pass.shadow, "render pass - shadow map", VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT );
    }

    // The screen map: the scene again, smaller, into its own images.
    //
    // Not a row of the table above because its multisampling is its own setting
    // - r_ext_multisample is the main pass's, this one has vk.screenMapSamples -
    // and because its depth is never wanted afterwards.
    {
        VkAttachmentDescription attachments[3];
        VkAttachmentReference   color_ref, depth_ref, resolve_ref;
        VkSubpassDescription    subpass;
        VkRenderPassCreateInfo  desc;
        const qboolean          msaa = ( (VkSampleCountFlagBits)vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT ) ? qtrue : qfalse;

        attachments[0].flags = 0;
        attachments[0].format = vk.color_format;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
#ifdef USE_BUFFER_CLEAR
        attachments[0].loadOp = msaa ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
#else
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
#endif
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        attachments[1].flags = 0;
        attachments[1].format = vk.depth_format;
        attachments[1].samples = (VkSampleCountFlagBits)vk.screenMapSamples;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        attachments[2].flags = 0;
        attachments[2].format = vk.color_format;
        attachments[2].samples = (VkSampleCountFlagBits)vk.screenMapSamples;
#ifdef USE_BUFFER_CLEAR
        attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
#else
        attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
#endif
        attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[2].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[2].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        color_ref.attachment = msaa ? 2 : 0;
        color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        resolve_ref.attachment = 0;
        resolve_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        depth_ref.attachment = 1;
        depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        Com_Memset( &subpass, 0, sizeof( subpass ) );
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_ref;
        subpass.pDepthStencilAttachment = &depth_ref;
        if ( msaa )
            subpass.pResolveAttachments = &resolve_ref;

        Com_Memset( &desc, 0, sizeof( desc ) );
        desc.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        desc.pAttachments = attachments;
        desc.attachmentCount = msaa ? 3 : 2;
        desc.pSubpasses = &subpass;
        desc.subpassCount = 1;
        desc.pDependencies = sceneDeps;
        desc.dependencyCount = 2;

        VK_CHECK( vkCreateRenderPass( vk.device, &desc, NULL, &vk.render_pass.screenmap ) );
        VK_SET_OBJECT_NAME( vk.render_pass.screenmap, "render pass - screenmap", VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT );

#ifdef VK_PBR_BRDFLUT
#ifdef VK_CUBEMAP
        // The cubemap faces are drawn with the screen map's description, minus
        // the multisampling: same colour format and load op, a single-sample
        // depth buffer, no resolve.
        if ( vk.cubemapActive )
        {
            attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;

            color_ref.attachment = 0;

            Com_Memset( &subpass, 0, sizeof( subpass ) );
            subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            subpass.colorAttachmentCount = 1;
            subpass.pColorAttachments = &color_ref;
            subpass.pDepthStencilAttachment = &depth_ref;

            desc.attachmentCount = 2;

            VK_CHECK( vkCreateRenderPass( vk.device, &desc, NULL, &vk.render_pass.cubemap ) );
            VK_SET_OBJECT_NAME( vk.render_pass.cubemap, "render pass - cubemap", VK_DEBUG_REPORT_OBJECT_TYPE_RENDER_PASS_EXT );
        }
#endif
#endif
    }

#ifdef VK_PBR_BRDFLUT
    // The BRDF lookup table: computed once into a two-channel image and then
    // sampled for the rest of the run, so it waits on memory reads rather than
    // on another pass's colour writes.
    if ( vk.cubemapActive )
    {
        VkSubpassDependency brdfDeps[2];

        Com_Memset( brdfDeps, 0, sizeof( brdfDeps ) );

        brdfDeps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        brdfDeps[0].dstSubpass = 0;
        brdfDeps[0].srcStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        brdfDeps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        brdfDeps[0].srcAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        brdfDeps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        brdfDeps[0].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        brdfDeps[1].srcSubpass = 0;
        brdfDeps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        brdfDeps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        brdfDeps[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        brdfDeps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        brdfDeps[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
        brdfDeps[1].dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;

        const vkColorPass_t brdflut = {
            &vk.render_pass.brdflut, "brdf lut", qtrue,
            VK_FORMAT_R16G16_SFLOAT, VK_ATTACHMENT_LOAD_OP_CLEAR,
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            brdfDeps, 2 };

        vk_create_color_pass( &brdflut );
    }
#endif
}

void vk_create_framebuffers()
{
    vk_debug("Create vk.framebuffers \n");

    VkImageView attachments[3];
    VkFramebufferCreateInfo desc;
    uint32_t i;
    
    desc.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = 0;
    desc.pAttachments = attachments;
    desc.layers = 1;
    
    for (i = 0; i < vk.swapchain_image_count; i++)
    {
        desc.renderPass = vk.render_pass.main;
        desc.attachmentCount = 2;
   
        if (i == 0) {
            desc.width = glConfig.vidWidth;
            desc.height = glConfig.vidHeight;
            attachments[0] = vk.color_image_view;
            attachments[1] = vk.depth_image_view;

            if (vk.msaaActive) {
                desc.attachmentCount = 3;
                attachments[2] = vk.msaa_image_view;
            }

            VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.main[i]));
            VK_SET_OBJECT_NAME(vk.framebuffers.main[i], "framebuffer - main", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
        }
        else {
            vk.framebuffers.main[i] = vk.framebuffers.main[0];
        }

        // gamma correction
        desc.renderPass = vk.render_pass.gamma;
        desc.attachmentCount = 1;
        desc.width = gls.windowWidth;
        desc.height = gls.windowHeight;
        attachments[0] = vk.swapchain_image_views[i];
        VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.gamma[i]));
        VK_SET_OBJECT_NAME(vk.framebuffers.gamma[i], "framebuffer - gamma-correction", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
    }

    vk_debug("Created vk.framebuffers with fbo off\n");

    // refraction
    {
        desc.renderPass = vk.render_pass.refraction.extract;
        desc.attachmentCount = 2;
        desc.width = glConfig.vidWidth;
        desc.height = glConfig.vidHeight;

        // set color and depth attachment
        attachments[0] = vk.color_image_view;
        attachments[1] = vk.depth_image_view;

        if ( vk.msaaActive )
        {
            desc.attachmentCount = 3;
            attachments[2] = vk.msaa_image_view;
        }

        VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.refraction.extract));
        VK_SET_OBJECT_NAME(vk.framebuffers.refraction.extract, "framebuffer - refraction extract", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
    }

    // depth resolve
    {
        desc.renderPass = vk.render_pass.depth_resolve;
        desc.attachmentCount = 1;
        desc.width = vk.sceneDepthActive ? glConfig.vidWidth : 1;
        desc.height = vk.sceneDepthActive ? glConfig.vidHeight : 1;
        attachments[0] = vk.scene_depth_image_view;

        VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.depth_resolve));
        VK_SET_OBJECT_NAME(vk.framebuffers.depth_resolve, "framebuffer - depth resolve", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
    }

    // shadow map
    if ( vk.shadowMapActive ) {
        desc.renderPass = vk.render_pass.shadow;
        desc.attachmentCount = 1;
        desc.width = vk.shadowMap.width;
        desc.height = vk.shadowMap.height;
        attachments[0] = vk.shadowMap.depth_image_view;

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.shadow ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.shadow, "framebuffer - shadow map", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }

    // screenmap
    desc.renderPass = vk.render_pass.screenmap;
    desc.attachmentCount = 2;
    desc.width = vk.screenMapWidth;
    desc.height = vk.screenMapHeight;

    // set color and depth attachment
    attachments[0] = vk.screenMap.color_image_view;
    attachments[1] = vk.screenMap.depth_image_view;

    if ((VkSampleCountFlagBits)vk.screenMapSamples > VK_SAMPLE_COUNT_1_BIT)
    {
        desc.attachmentCount = 3;
        attachments[2] = vk.screenMap.color_image_view_msaa;
    }

    VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.screenmap));
    VK_SET_OBJECT_NAME(vk.framebuffers.screenmap, "framebuffer - screenmap", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);

#ifdef VK_CUBEMAP
    if ( vk.cubemapActive )
    {
        // cubemap
        desc.renderPass = vk.render_pass.cubemap;
        desc.attachmentCount = 2;
        desc.width = REF_CUBEMAP_SIZE;
        desc.height = REF_CUBEMAP_SIZE;
        
        attachments[1] = vk.cubeMap.depth_image_view;

        for ( int j = 0; j < 6; j++  ) 
        {
            attachments[0] = vk.cubeMap.color_image_view[j+1];

            VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.cubemap[j] ) );
            VK_SET_OBJECT_NAME( vk.framebuffers.cubemap[j], va( "framebuffer - cubemap face %d", j ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        } 
    }
#endif


    if ( vk.capture.image != VK_NULL_HANDLE )
    {
        attachments[0] = vk.capture.image_view;

        desc.renderPass = vk.render_pass.capture;
        desc.pAttachments = attachments;
        desc.attachmentCount = 1;
        desc.width = gls.captureWidth;
        desc.height = gls.captureHeight;

        VK_CHECK(vkCreateFramebuffer(vk.device, &desc, NULL, &vk.framebuffers.capture));
        VK_SET_OBJECT_NAME(vk.framebuffers.capture, "framebuffer - capture", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT);
    }

    if( vk.dglowActive )
    {
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        desc.renderPass = vk.render_pass.dglow.extract;
        desc.width = width;
        desc.height = height;

        desc.attachmentCount = 2;
        attachments[0] = vk.dglow_image_view[0];
        attachments[1] = vk.depth_image_view;

        if ( vk.msaaActive ) {
            desc.attachmentCount = 3;
            attachments[2] = vk.dglow_msaa_image_view;
        }

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.extract ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.dglow.extract, "framebuffer - dglow extract", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        for ( i = 0; i < ARRAY_LEN( vk.framebuffers.dglow.blur ); i += 2 )
        {
            width /= 2;
            height /= 2;

            desc.renderPass = vk.render_pass.dglow.blur[i];
            desc.width = width;
            desc.height = height;    
            desc.attachmentCount = 1;

            attachments[0] = vk.dglow_image_view[i + 0 + 1];
            VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.blur[i + 0] ) );

            attachments[0] = vk.dglow_image_view[i + 1 + 1];
            VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.dglow.blur[i + 1] ) );

            VK_SET_OBJECT_NAME( vk.framebuffers.dglow.blur[i + 0], va( "framebuffer - dglow blur %i", i + 0 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
            VK_SET_OBJECT_NAME( vk.framebuffers.dglow.blur[i + 1], va( "framebuffer - dglow blur %i", i + 1 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        }
    }

    if ( vk.aoActive )
    {
        // glConfig and not vk.renderWidth: this runs while nothing is being
        // rendered, so the render size is whatever the last pass left behind -
        // which on the first call is zero, and a framebuffer of zero is three
        // validation errors and no attachment. The tone map beside it takes the
        // same two numbers for the same reason.
        desc.renderPass = vk.render_pass.ao;
        desc.attachmentCount = 1;
        desc.width = vk.aoWidth;
        desc.height = vk.aoHeight;
        attachments[0] = vk.ao.image_view;

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.ao ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.ao, "framebuffer - ambient occlusion", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        // The blur's target, through the SAME render pass. A render pass and a
        // framebuffer are compatible by the formats of their attachments, not
        // by identity, and these two attachments are the same format at the
        // same size - so one description and two framebuffers is the whole of
        // the second pass.
        attachments[0] = vk.aoBlur.image_view;

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.ao_blur ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.ao_blur, "framebuffer - ambient occlusion blur", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }

    if ( vk.tonemapActive )
    {
        desc.renderPass = vk.render_pass.tonemap;
        desc.width = glConfig.vidWidth;
        desc.height = glConfig.vidHeight;
        desc.attachmentCount = 1;
        attachments[0] = vk.tonemap.image_view;

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.tonemap ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.tonemap, "framebuffer - tone map", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }

    if ( vk.bloomActive )
    {
        uint32_t width = gls.captureWidth;
        uint32_t height = gls.captureHeight;

        // bloom color extraction
        desc.renderPass = vk.render_pass.bloom.extract;
        desc.width = width;
        desc.height = height;

        desc.attachmentCount = 1;
        attachments[0] = vk.bloom_image_view[0];

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.extract ) );

        VK_SET_OBJECT_NAME( vk.framebuffers.bloom.extract, "framebuffer - bloom extraction", VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );

        for ( i = 0; i < ARRAY_LEN(vk.framebuffers.bloom.blur); i += 2 )
        {
            width /= 2;
            height /= 2;

            desc.renderPass = vk.render_pass.bloom.blur[i];
            desc.width = width;
            desc.height = height;    
            desc.attachmentCount = 1;

            attachments[0] = vk.bloom_image_view[i + 0 + 1];
            VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.blur[i + 0] ) );

            attachments[0] = vk.bloom_image_view[i + 1 + 1];
            VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.bloom.blur[i + 1] ) );

            VK_SET_OBJECT_NAME( vk.framebuffers.bloom.blur[i + 0], va( "framebuffer - bloom blur %i", i + 0 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
            VK_SET_OBJECT_NAME( vk.framebuffers.bloom.blur[i + 1], va( "framebuffer - bloom blur %i", i + 1 ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
        }
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.cubemapActive )
    {
        desc.renderPass = vk.render_pass.brdflut;
        desc.width = desc.height = 512;  
        desc.attachmentCount = 1;

        attachments[0] = vk.brdflut_image_view;

        VK_CHECK( vkCreateFramebuffer( vk.device, &desc, NULL, &vk.framebuffers.brdflut ) );
        VK_SET_OBJECT_NAME( vk.framebuffers.brdflut, va( "framebuffer - brdf LUT" ), VK_DEBUG_REPORT_OBJECT_TYPE_FRAMEBUFFER_EXT );
    }
#endif
}

void vk_destroy_render_passes( void )
{
    uint32_t i;

    vk_debug("Destroy vk.render_pass\n");

    if ( vk.render_pass.main != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.main, NULL );
        vk.render_pass.main = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.bloom.extract != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.bloom.extract, NULL );
        vk.render_pass.bloom.extract = VK_NULL_HANDLE;
    }

    for ( i = 0; i < ARRAY_LEN( vk.render_pass.bloom.blur ); i++) {
        if ( vk.render_pass.bloom.blur[i] != VK_NULL_HANDLE ) {
            vkDestroyRenderPass( vk.device, vk.render_pass.bloom.blur[i], NULL );
            vk.render_pass.bloom.blur[i] = VK_NULL_HANDLE;
        }
    }

    if ( vk.render_pass.bloom.blend != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.bloom.blend, NULL );
        vk.render_pass.bloom.blend = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.screenmap != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.screenmap, NULL );
        vk.render_pass.screenmap = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.gamma != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.gamma, NULL );
        vk.render_pass.gamma = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.refraction.extract != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.refraction.extract, NULL );
        vk.render_pass.refraction.extract = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.post_depth != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.post_depth, NULL );
        vk.render_pass.post_depth = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.ao != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.ao, NULL );
        vk.render_pass.ao = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.tonemap != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.tonemap, NULL );
        vk.render_pass.tonemap = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.shadow != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.shadow, NULL );
        vk.render_pass.shadow = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.depth_resolve != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.depth_resolve, NULL );
        vk.render_pass.depth_resolve = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.capture != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.capture, NULL );
        vk.render_pass.capture = VK_NULL_HANDLE;
    }

    if ( vk.render_pass.dglow.extract != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.dglow.extract, NULL );
        vk.render_pass.dglow.extract = VK_NULL_HANDLE;
    }

    for ( i = 0; i < ARRAY_LEN( vk.render_pass.dglow.blur ); i++ ) {
        if ( vk.render_pass.dglow.blur[i] != VK_NULL_HANDLE ) {
            vkDestroyRenderPass( vk.device, vk.render_pass.dglow.blur[i], NULL );
            vk.render_pass.dglow.blur[i] = VK_NULL_HANDLE;
        }
    }

    if ( vk.render_pass.dglow.blend != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.dglow.blend, NULL );
        vk.render_pass.dglow.blend = VK_NULL_HANDLE;
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.render_pass.brdflut != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.brdflut, NULL );
        vk.render_pass.brdflut = VK_NULL_HANDLE;
    }
#endif

#ifdef VK_CUBEMAP
    if ( vk.render_pass.cubemap != VK_NULL_HANDLE ) {
        vkDestroyRenderPass( vk.device, vk.render_pass.cubemap, NULL );
        vk.render_pass.cubemap = VK_NULL_HANDLE;
    }
#endif
}

void vk_destroy_framebuffers( void )
{
    uint32_t i;

    vk_debug("Destroy vk.framebuffers\n");

    for ( i = 0; i < vk.swapchain_image_count; i++ )
    {
        if ( vk.framebuffers.main[i] != VK_NULL_HANDLE ) {
            if ( i == 0 ) {
                vkDestroyFramebuffer( vk.device, vk.framebuffers.main[i], NULL );
            }
            vk.framebuffers.main[i] = VK_NULL_HANDLE;
        }
        if ( vk.framebuffers.gamma[i] != VK_NULL_HANDLE ) {
            vkDestroyFramebuffer( vk.device, vk.framebuffers.gamma[i], NULL );
            vk.framebuffers.gamma[i] = VK_NULL_HANDLE;
        }
    }

    // Created in vk_create_framebuffers next to the others and destroyed
    // nowhere, so it was still alive at vkDestroyDevice - and, because
    // vid_restart recreates it, leaked once per restart rather than once.
    if ( vk.framebuffers.refraction.extract != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.refraction.extract, NULL );
        vk.framebuffers.refraction.extract = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.ao_blur != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.ao_blur, NULL );
        vk.framebuffers.ao_blur = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.ao != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.ao, NULL );
        vk.framebuffers.ao = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.tonemap != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.tonemap, NULL );
        vk.framebuffers.tonemap = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.shadow != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.shadow, NULL );
        vk.framebuffers.shadow = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.depth_resolve != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.depth_resolve, NULL );
        vk.framebuffers.depth_resolve = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.bloom.extract != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.bloom.extract, NULL );
        vk.framebuffers.bloom.extract = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.screenmap != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer(vk.device, vk.framebuffers.screenmap, NULL);
        vk.framebuffers.screenmap = VK_NULL_HANDLE;
    }

    if ( vk.framebuffers.capture != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.capture, NULL );
        vk.framebuffers.capture = VK_NULL_HANDLE;
    }

    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.bloom.blur ); i++ ) {
        if ( vk.framebuffers.bloom.blur[i] != VK_NULL_HANDLE ) {
            vkDestroyFramebuffer( vk.device, vk.framebuffers.bloom.blur[i], NULL );
            vk.framebuffers.bloom.blur[i] = VK_NULL_HANDLE;
        }
    }

    if ( vk.framebuffers.dglow.extract != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.dglow.extract, NULL );
        vk.framebuffers.dglow.extract = VK_NULL_HANDLE;
    }

    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.dglow.blur ); i++ ) {
        if ( vk.framebuffers.dglow.blur[i] != VK_NULL_HANDLE ) {
            vkDestroyFramebuffer( vk.device, vk.framebuffers.dglow.blur[i], NULL );
            vk.framebuffers.dglow.blur[i] = VK_NULL_HANDLE;
        }
    }

#ifdef VK_PBR_BRDFLUT
    if ( vk.framebuffers.brdflut != VK_NULL_HANDLE ) {
        vkDestroyFramebuffer( vk.device, vk.framebuffers.brdflut, NULL );
        vk.framebuffers.brdflut = VK_NULL_HANDLE;
    }
#endif

#ifdef VK_CUBEMAP
    for ( i = 0; i < ARRAY_LEN( vk.framebuffers.cubemap ); i++ ) {
        if ( vk.framebuffers.cubemap[i] != VK_NULL_HANDLE ) {
            vkDestroyFramebuffer( vk.device, vk.framebuffers.cubemap[i], NULL );
            vk.framebuffers.cubemap[i] = VK_NULL_HANDLE;
        }
    }
#endif
}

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

static void vk_begin_render_pass( VkRenderPass renderPass, VkFramebuffer frameBuffer, 
    qboolean clearValues, uint32_t width, uint32_t height )
{
    VkRenderPassBeginInfo render_pass_begin_info;
    VkClearValue clear_values[3];

    // Begin render pass.
    render_pass_begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    render_pass_begin_info.pNext = NULL;
    render_pass_begin_info.renderPass = renderPass;
    render_pass_begin_info.framebuffer = frameBuffer;
    render_pass_begin_info.renderArea.offset.x = 0;
    render_pass_begin_info.renderArea.offset.y = 0;
    render_pass_begin_info.renderArea.extent.width = width;
    render_pass_begin_info.renderArea.extent.height = height;

    if ( clearValues ) {
        /// attachments layout:
        // [0] - resolve/color/presentation
        // [1] - depth/stencil
        // [2] - multisampled color, optional

        Com_Memset( clear_values, 0, sizeof(clear_values) );

#ifdef USE_BUFFER_CLEAR
        switch( vk.renderPassIndex ){
            case RENDER_PASS_MAIN:
                    Com_Memcpy( clear_values[(int)(vk.msaaActive ? 2 : 0)].color.float32, tr.clearColor, sizeof(vec4_t) );
                break;
            case RENDER_PASS_DGLOW:
            case RENDER_PASS_REFRACTION:
                    clear_values[ (int)( vk.msaaActive ? 2 : 0 )  ].color = { { 0.0f, 0.0f, 0.0f, 1.0f } };
                break;
            case RENDER_PASS_CUBEMAP:
                    clear_values[ (int)( vk.msaaActive ? 2 : 0 )  ].color = { { 1.0f, 0.0f, 0.0f, 1.0f } };
                break;
            default:
                break;
        }
#endif
#ifndef USE_REVERSED_DEPTH
        clear_values[1].depthStencil.depth = 1.0;
#endif

        //render_pass_begin_info.clearValueCount = ARRAY_LEN(clear_values);
        render_pass_begin_info.clearValueCount = vk.msaaActive ? 3 : 2;
        render_pass_begin_info.pClearValues = clear_values;

        vk_world.dirty_depth_attachment = 0;  
    }
    else {
        render_pass_begin_info.clearValueCount = 0;
        render_pass_begin_info.pClearValues = NULL;
    }

    vkCmdBeginRenderPass( vk.cmd->command_buffer, &render_pass_begin_info, VK_SUBPASS_CONTENTS_INLINE );

    // break mirrors combined with saber dglow. descriptors are not restored?
    // investigation required. (anyway, id like to implement depth-prepass, which would streamline dglow pass with main pass)
	//vk.cmd->last_pipeline = VK_NULL_HANDLE;
	//vk.cmd->depth_range = DEPTH_RANGE_COUNT; // breaks dglow viewport size
}

static void vk_begin_screenmap_render_pass( void )
{
    VkFramebuffer frameBuffer = vk.framebuffers.screenmap;

    vk.renderPassIndex = RENDER_PASS_SCREENMAP;

    vk.renderWidth = vk.screenMapWidth;
    vk.renderHeight = vk.screenMapHeight;
    vk.renderScaleX = (float)vk.renderWidth / (float)glConfig.vidWidth;
    vk.renderScaleY = (float)vk.renderHeight / (float)glConfig.vidHeight;

    vk_begin_render_pass(vk.render_pass.screenmap, frameBuffer, qtrue, vk.renderWidth, vk.renderHeight);
}

#ifdef VK_CUBEMAP
void vk_begin_cubemap_render_pass( void )
{
    VkFramebuffer frameBuffer = vk.framebuffers.cubemap[backEnd.viewParms.targetCubeLayer];

    vk.renderPassIndex = RENDER_PASS_CUBEMAP;

    vk.renderWidth = REF_CUBEMAP_SIZE;
    vk.renderHeight = REF_CUBEMAP_SIZE;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass(vk.render_pass.cubemap, frameBuffer, qtrue, vk.renderWidth, vk.renderHeight);

    Com_Printf("render cube face %d\n", backEnd.viewParms.targetCubeLayer );
}
#endif

void vk_begin_main_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_MAIN );

    VkFramebuffer frameBuffer = vk.framebuffers.main[vk.cmd->swapchain_image_index];

    vk.renderPassIndex = RENDER_PASS_MAIN;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass(vk.render_pass.main, frameBuffer, qtrue, vk.renderWidth, vk.renderHeight);
}

void vk_begin_post_blend_render_pass( VkRenderPass renderpass, qboolean clearValues )
{
	vk_gpu_zone_begin( VKZ_POST );

    VkFramebuffer frameBuffer = vk.framebuffers.main[vk.cmd->swapchain_image_index];

    vk.renderPassIndex = RENDER_PASS_POST_BLEND;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( renderpass, frameBuffer, clearValues, vk.renderWidth, vk.renderHeight);
}

// The occlusion target's own size and not the frame's - see vk_ao_size. The
// viewport comes from these two numbers, so a pass begun with the frame's size
// against a half-sized framebuffer would draw the quad four times too big and
// keep only the corner of it.
void vk_begin_ao_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_AO );

    vk.renderWidth = vk.aoWidth;
    vk.renderHeight = vk.aoHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.ao, vk.framebuffers.ao, qfalse, vk.renderWidth, vk.renderHeight );
}

void vk_begin_ao_blur_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_AO );

    vk.renderWidth = vk.aoWidth;
    vk.renderHeight = vk.aoHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.ao, vk.framebuffers.ao_blur, qfalse, vk.renderWidth, vk.renderHeight );
}

void vk_begin_tonemap_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_POST );

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.tonemap, vk.framebuffers.tonemap, qfalse, vk.renderWidth, vk.renderHeight );
}

/*
=================
vk_begin_shadow_render_pass

The light's own pass. Its own function rather than a call to vk_begin_render_pass
because of the clear: that one writes the depth clear into clear_values[1] and
asks for two or three of them, which is the layout of the MAIN framebuffer -
colour, depth, and a multisampled colour if there is one. This framebuffer has
exactly one attachment and it is the depth, so the clear it wants is one value at
index zero. Handing it the other shape clears the wrong attachment, which here
means clearing nothing and leaving the previous light's depth in place.
=================
*/
void vk_begin_shadow_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_SHADOW );

    VkRenderPassBeginInfo   begin_info;
    VkClearValue            clear_value;

    vk.renderPassIndex = RENDER_PASS_SHADOW;

    // Every draw in a face's sweep covers one tile; see get_viewport_rect. The
    // render area is the whole atlas, because beginning the pass is what clears
    // it and all six faces are cleared together, once.
    vk.renderWidth = vk.shadowMap.width;
    vk.renderHeight = vk.shadowMap.height;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    Com_Memset( &clear_value, 0, sizeof( clear_value ) );
#ifdef USE_REVERSED_DEPTH
    clear_value.depthStencil.depth = 0.0f;
#else
    clear_value.depthStencil.depth = 1.0f;
#endif

    begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin_info.pNext = NULL;
    begin_info.renderPass = vk.render_pass.shadow;
    begin_info.framebuffer = vk.framebuffers.shadow;
    begin_info.renderArea.offset.x = 0;
    begin_info.renderArea.offset.y = 0;
    begin_info.renderArea.extent.width = vk.shadowMap.width;
    begin_info.renderArea.extent.height = vk.shadowMap.height;
    begin_info.clearValueCount = 1;
    begin_info.pClearValues = &clear_value;

    vkCmdBeginRenderPass( vk.cmd->command_buffer, &begin_info, VK_SUBPASS_CONTENTS_INLINE );

    // The pass that follows this one is the scene's, at the scene's size, and
    // the dynamic state this pass sets is the map's. Nothing else invalidates
    // it, so without these two the first draw back in the main pass keeps the
    // 1024x1024 viewport it found.
    vk.cmd->depth_range = DEPTH_RANGE_COUNT;
    Com_Memset( &vk.cmd->scissor_rect, 0, sizeof( vk.cmd->scissor_rect ) );
}

void vk_begin_bloom_extract_render_pass( void )
{
	vk_gpu_zone_begin( VKZ_BLOOM );

    VkFramebuffer frameBuffer = vk.framebuffers.bloom.extract;

    //vk.renderPassIndex = RENDER_PASS_BLOOM_EXTRACT; // doesn't matter, we will use dedicated pipelines

    vk.renderWidth = gls.captureWidth;
    vk.renderHeight = gls.captureHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass(vk.render_pass.bloom.extract, frameBuffer, qfalse, vk.renderWidth, vk.renderHeight);
}

void vk_begin_bloom_blur_render_pass( uint32_t index )
{
	vk_gpu_zone_begin( VKZ_BLOOM );

    VkFramebuffer frameBuffer = vk.framebuffers.bloom.blur[index];

    vk.renderWidth = gls.captureWidth / (2 << (index / 2));
    vk.renderHeight = gls.captureHeight / (2 << (index / 2));
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.bloom.blur[index], frameBuffer, qfalse, vk.renderWidth, vk.renderHeight );
}

void vk_begin_dglow_blur_render_pass( uint32_t index )
{
    VkFramebuffer frameBuffer = vk.framebuffers.dglow.blur[index];

    vk.renderWidth = gls.captureWidth / (2 << (index / 2));
    vk.renderHeight = gls.captureHeight / (2 << (index / 2));
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.dglow.blur[index], frameBuffer, qfalse, vk.renderWidth, vk.renderHeight );
}

void vk_begin_dglow_extract_render_pass( void )
{
    VkFramebuffer frameBuffer = vk.framebuffers.dglow.extract;

    vk.renderPassIndex = RENDER_PASS_DGLOW;

    vk.renderWidth = gls.captureWidth;
    vk.renderHeight = gls.captureHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0f;

    vk_begin_render_pass( vk.render_pass.dglow.extract, frameBuffer, qtrue, vk.renderWidth, vk.renderHeight );
}

#ifdef VK_PBR_BRDFLUT
void vk_create_brfdlut( void )
{
    if ( !vk.cubemapActive ) 
    {
        vk.brdflut_image_descriptor = tr.whiteImage->descriptor_set;
        return;
    }

    VkRenderPassBeginInfo   begin_info;
    VkClearValue            clear_values[1];
    VkCommandBuffer         command_buffer;
    VkViewport              viewport{};
    VkRect2D                scissor_rect{};
    uint32_t                size;

    command_buffer = vk_begin_command_buffer();
    size = 512;
    
    begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    begin_info.pNext = NULL;
    begin_info.renderPass = vk.render_pass.brdflut;
    begin_info.framebuffer = vk.framebuffers.brdflut;
    begin_info.renderArea.offset.x = 0;
    begin_info.renderArea.offset.y = 0;
    begin_info.renderArea.extent.width = size;
    begin_info.renderArea.extent.height = size;

    Com_Memset( clear_values, 0, sizeof( clear_values ) );
    clear_values[0].color.float32[3] = 1.0f;

    begin_info.clearValueCount = 1;
    begin_info.pClearValues = clear_values;
	
    Com_Memset( &viewport, 0, sizeof( viewport ) );
    viewport.width = viewport.height = (float)size;
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    Com_Memset( &scissor_rect, 0, sizeof( scissor_rect ) );
    scissor_rect.extent.width = scissor_rect.extent.height = size;

    vkCmdBeginRenderPass( command_buffer, &begin_info, VK_SUBPASS_CONTENTS_INLINE );
    vkCmdSetScissor( command_buffer, 0, 1, &scissor_rect );
    vkCmdSetViewport( command_buffer, 0, 1, &viewport ); 
    vkCmdBindPipeline( command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.brdflut_pipeline );
    vkCmdBindDescriptorSets( command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_brdflut, 0, 1, &vk.brdflut_image_descriptor, 0, NULL );
    vkCmdDraw( command_buffer, 4, 1, 0, 0 );	
    vkCmdEndRenderPass( command_buffer );

    vk_end_command_buffer( command_buffer, __func__ );
}
#endif

void vk_refraction_extract( void ) {
    VkImage srcImage;
	VkImage dstImage;
	VkImageLayout srcImageLayout;

	srcImageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	srcImage = vk.color_image;
	dstImage = vk.refraction_extract_image;

    vk_record_image_layout_transition( vk.cmd->command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
		srcImageLayout,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		0, 0 );
	
	vk_record_image_layout_transition( vk.cmd->command_buffer, dstImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		0, 0 );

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

		vkCmdBlitImage( vk.cmd->command_buffer, srcImage,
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

		vkCmdCopyImage(vk.cmd->command_buffer, srcImage, 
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

			vk_record_mip_layout_transition( vk.cmd->command_buffer, dstImage, level - 1,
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

			vkCmdBlitImage( vk.cmd->command_buffer,
				dstImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				1, &mip, VK_FILTER_LINEAR );

			// Done with it as a source; put it back so the whole-image
			// transition below finds every level in the same layout.
			vk_record_mip_layout_transition( vk.cmd->command_buffer, dstImage, level - 1,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

			w = nw;
			h = nh;
		}
	}

	// restore previous layouts
	vk_record_image_layout_transition( vk.cmd->command_buffer, dstImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0, 0 );
	
	vk_record_image_layout_transition( vk.cmd->command_buffer, srcImage, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		srcImageLayout,
		0, 0 );
}

void vk_begin_post_refraction_extract_render_pass( void )
{
    VkFramebuffer frameBuffer = vk.framebuffers.refraction.extract;

    vk.renderPassIndex = RENDER_PASS_REFRACTION;

    vk.renderWidth = glConfig.vidWidth;
    vk.renderHeight = glConfig.vidHeight;
    vk.renderScaleX = vk.renderScaleY = 1.0;

    vk_begin_render_pass( vk.render_pass.refraction.extract, frameBuffer, qfalse, vk.renderWidth, vk.renderHeight );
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

	// The depth attachment becomes a texture for the length of one draw. The
	// layout it goes to is the depth-specific read-only one rather than the
	// general shader-read one: the image is still a depth image, and drivers
	// are entitled to keep it in a depth-specific arrangement.
	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.depth_image, aspect,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		0, 0 );

	// The colour of the scene, for whatever is about to refract it. A straight
	// copy and not a resolve: vk.color_image is the single-sample attachment the
	// multisampled one is already resolved into, so there is nothing left to
	// resolve and nothing to hide behind a shader.
	if ( backEnd.needSceneColor && vk.scene_color_image != VK_NULL_HANDLE )
	{
		VkImageCopy region;

		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 0 );

		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.scene_color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );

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

		vkCmdCopyImage( vk.cmd->command_buffer,
			vk.color_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			vk.scene_color_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &region );

		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.scene_color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );

		vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
	}

	vk_begin_depth_resolve_render_pass();
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.depth_resolve_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.depth_sample_descriptor, 0, NULL );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
	vk_end_render_pass();

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.depth_image, aspect,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		0, 0 );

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

void vk_begin_depth_resolve_render_pass( void )
{
	VkFramebuffer frameBuffer = vk.framebuffers.depth_resolve;

	vk.renderPassIndex = RENDER_PASS_POST_BLEND;

	vk.renderWidth = glConfig.vidWidth;
	vk.renderHeight = glConfig.vidHeight;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	vk_begin_render_pass( vk.render_pass.depth_resolve, frameBuffer, qfalse, vk.renderWidth, vk.renderHeight );
}

void vk_begin_post_depth_extract_render_pass( void )
{
	VkFramebuffer frameBuffer = vk.framebuffers.main[vk.cmd->swapchain_image_index];

	// Deliberately still RENDER_PASS_MAIN: the pass is compatible with the main
	// one and the surfaces drawn in it are ordinary surfaces, so they want the
	// ordinary pipelines.
	vk.renderPassIndex = RENDER_PASS_MAIN;

	vk.renderWidth = glConfig.vidWidth;
	vk.renderHeight = glConfig.vidHeight;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	vk_begin_render_pass( vk.render_pass.post_depth, frameBuffer, qfalse, vk.renderWidth, vk.renderHeight );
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

	// Everything this command buffer submitted has now completed, so anything it
	// was still referring to can finally be destroyed. See vk_retire_image: an
	// image_t is a slot and re-uploading one replaces the VkImage behind it,
	// which used to be destroyed on the spot while a submission still read it.
	// This is the point at which that is legal.
	vk_release_retired_images( vk.cmd );

	// Same point, same reason: the pixel this slot carries was written by that
	// submission, and the fence above is what says it finished.
	vk_tonemap_exposure();

	if ( !WIN_VK_IsMinimized() && !vk.cmd->swapchain_image_acquired && backEnd.viewParms.targetCube == NULL ) {
		qboolean		retry = qfalse;
		const int64_t	acquireBegan = Sys_Nanoseconds();
_retry:
        res = vkAcquireNextImageKHR( vk.device, vk.swapchain, 1 * 1000000000ULL, vk.cmd->image_acquired, VK_NULL_HANDLE, &vk.cmd->swapchain_image_index );
		// when running via RDP: "Application has already acquired the maximum number of images (0x2)"
		// probably caused by "device lost" errors
		if ( res < 0 ) {
			if ( res == VK_ERROR_OUT_OF_DATE_KHR && retry == qfalse ) {
				// swapchain re-creation needed
				retry = qtrue;
				vk_restart_swapchain( __func__ );
				goto _retry;
			} else {
				Com_Error( ERR_FATAL, "vkAcquireNextImageKHR returned %s", vk_result_string( res ) );
			}
		}
        vk.cmd->swapchain_image_acquired = qtrue;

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

	if ( vk.swapchain_images_inited[ vk.cmd->swapchain_image_index ] == qfalse ) {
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
    vkCmdEndRenderPass(vk.cmd->command_buffer);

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

  THE RENDER PASSES SURVIVE. vk_destroy_render_passes is reached only from
  vk_shutdown and from the swapchain rebuild, and a map change is neither: the
  destroyWindow branch in RE_Shutdown is what calls vk_shutdown, and it is false
  here. A pipeline outliving its render pass would be the one way this could go
  wrong quietly.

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

            // render to capture FBO
            vk_begin_render_pass(vk.render_pass.capture, vk.framebuffers.capture, qfalse, gls.captureWidth, gls.captureHeight);
            vkCmdBindPipeline(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.capture_pipeline);
            vkCmdBindDescriptorSets(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL);

            {
                // THE SAME PUSH AS THE GAMMA PASS, and forgetting it made every
                // screenshot a different picture from the one on the screen.
                //
                // This pass runs the same shader module and shares the same
                // push range as the occlusion pass, which writes nine floats
                // into it. Without a push of its own the shader read whatever
                // was left there - a radius, a step count, anything - as its
                // overbright multiply. Measured before the fix: a retail frame
                // came back at a mean of 28 where the screen showed 91.
                //
                // Every screenshot in this project comes through here, which
                // means every bench frame does.
                const float obScale = backEnd.doneOverbright
                    ? 1.0f : (float)( 1 << tr.overbrightBits );

                vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
                    VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &obScale );
            }

            vkCmdDraw(vk.cmd->command_buffer, 4, 1, 0, 0);
        }

        if ( !WIN_VK_IsMinimized() && backEnd.viewParms.targetCube == NULL ) {
            vk_end_render_pass();

            vk.renderWidth = gls.windowWidth;
            vk.renderHeight = gls.windowHeight;
            vk.renderScaleX = vk.renderScaleY = 1.0;

            vk_begin_render_pass( vk.render_pass.gamma, vk.framebuffers.gamma[vk.cmd->swapchain_image_index], qfalse, vk.renderWidth, vk.renderHeight );
            vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.gamma_pipeline );
            vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );

            {
                // ONE MULTIPLY, AND ONLY IF THE CURVE DID NOT DO IT.
                //
                // The overbright belongs before a tone curve, so vk_tonemap
                // folds it into the exposure and says so. With no curve there
                // is nothing to be before, and this pass does it exactly as it
                // always did. Both would be the multiply twice; neither would
                // be a picture darker by that factor.
                const float obScale = backEnd.doneOverbright
                    ? 1.0f : (float)( 1 << tr.overbrightBits );

                vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
                    VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &obScale );
            }

            vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
            
        }
    }

    vk_end_render_pass();

	// The bottom of the pipe, so it is written after everything this submission
	// asked the card to do has actually finished - not after the last command
	// was recorded, which is what TOP_OF_PIPE would mean here and would measure
	// the recording rather than the work.
	if ( vk.timestampPool != VK_NULL_HANDLE ) {
		vkCmdWriteTimestamp( vk.cmd->command_buffer,
			VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk.timestampPool,
			(uint32_t)( vk.cmd_index * 2 + 1 ) );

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
			break;
		case VK_SUBOPTIMAL_KHR:
		case VK_ERROR_OUT_OF_DATE_KHR:
			// swapchain re-creation needed
			vk_restart_swapchain( __func__ );
			break;
		case VK_ERROR_DEVICE_LOST:
			// we can ignore that
			CL_RefPrintf( PRINT_DEVELOPER, "vkQueuePresentKHR: device lost\n" );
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