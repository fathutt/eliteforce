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

void vk_create_command_pool( void )
{
    VkCommandPoolCreateInfo desc;
    desc.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    desc.pNext = NULL;
    desc.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    desc.queueFamilyIndex = vk.queue_family_index;

    VK_CHECK( vkCreateCommandPool( vk.device, &desc, NULL, &vk.command_pool ) );
    VK_SET_OBJECT_NAME( vk.command_pool, "command pool", VK_DEBUG_REPORT_OBJECT_TYPE_COMMAND_POOL_EXT );

    vk_debug("Create command pool: vk.command_pool \n");
}

void vk_create_command_buffer( void )
{
    uint32_t i;

    for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ ) {
        VkCommandBufferAllocateInfo alloc_info;
        alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc_info.pNext = NULL;
        alloc_info.commandPool = vk.command_pool;
        alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc_info.commandBufferCount = 1;

        VK_CHECK( vkAllocateCommandBuffers( vk.device, &alloc_info, &vk.tess[i].command_buffer ) );

        vk_debug( va("Create command buffer: vk.cmd->command_buffer[%d] \n", i ) );
    }

	if ( vk.useUploadQueue )
	{
		VkCommandBufferAllocateInfo alloc_info;

		alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		alloc_info.pNext = NULL;
		alloc_info.commandPool = vk.command_pool;
		alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		alloc_info.commandBufferCount = 1;

		VK_CHECK( vkAllocateCommandBuffers( vk.device, &alloc_info, &vk.staging_command_buffer ) );
	}
	else
	{
		vk.staging_command_buffer = VK_NULL_HANDLE;
	}
}

VkCommandBuffer vk_begin_command_buffer( void )
{
    VkCommandBufferBeginInfo begin_info;
    VkCommandBufferAllocateInfo alloc_info;
    VkCommandBuffer command_buffer;

    alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    alloc_info.pNext = NULL;
    alloc_info.commandPool = vk.command_pool;
    alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc_info.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(vk.device, &alloc_info, &command_buffer));

    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.pNext = NULL;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    begin_info.pInheritanceInfo = NULL;
    VK_CHECK(vkBeginCommandBuffer(command_buffer, &begin_info));

    return command_buffer;
}

/*
WHAT THE ONE-SHOT PATH COSTS, MEASURED RATHER THAN ASSUMED.

RG-08 says removing the vkQueueWaitIdle below "will noticeably speed up map
loading". That is a reasonable guess written down two weeks ago and it is still
a guess: nobody has counted the submissions or timed the waits. The frame
profiler measures frames, and this happens between them.

So the number comes first. Every one-shot submission is counted and every wait
is timed, and RE_EndRegistration prints the pair once per load and clears it. If
it says four milliseconds over eleven submissions, RG-08 is not worth the
synchronisation it would need; if it says two seconds over six hundred, it is
the first thing to do.

Counting is two integers and one Sys_Milliseconds around a call that already
blocks, so the measurement cannot be what makes it slow.
*/
int	vk_one_shot_count;
int	vk_one_shot_wait_ms;
int	vk_one_shot_worst_ms;
const char *vk_one_shot_worst_where;

void vk_end_command_buffer( VkCommandBuffer command_buffer, const char *location )
{
	int wait_started, waited;

	const VkPipelineStageFlags wait_dst_stage_mask = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};
	VkSemaphore waits;
    VkSubmitInfo submit_info;
    VkCommandBuffer cmdbuf[1];
    VkResult res;

    cmdbuf[0] = command_buffer;

    VK_CHECK(vkEndCommandBuffer(command_buffer));

    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.pNext = NULL;
	if ( vk.rendering_finished != VK_NULL_HANDLE ) {
		waits = vk.rendering_finished;
		vk.rendering_finished = VK_NULL_HANDLE;
		submit_info.waitSemaphoreCount = 1;
		submit_info.pWaitSemaphores = &waits;
		submit_info.pWaitDstStageMask = &wait_dst_stage_mask;
	} else 
	{
		submit_info.waitSemaphoreCount = 0;
		submit_info.pWaitSemaphores = NULL;
		submit_info.pWaitDstStageMask = NULL;
	}
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = cmdbuf;
    submit_info.signalSemaphoreCount = 0;
    submit_info.pSignalSemaphores = NULL;

    VK_CHECK( vkQueueSubmit( vk.queue, 1, &submit_info, VK_NULL_HANDLE ) );

	wait_started = Sys_Milliseconds();
	VK_CHECK( vkQueueWaitIdle( vk.queue ) );
	waited = Sys_Milliseconds() - wait_started;

	vk_one_shot_count++;
	vk_one_shot_wait_ms += waited;
	if ( waited > vk_one_shot_worst_ms ) {
		vk_one_shot_worst_ms = waited;
		vk_one_shot_worst_where = location;
	}

    vkFreeCommandBuffers(vk.device, vk.command_pool, 1, cmdbuf);
}