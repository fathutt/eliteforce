/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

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

#ifdef USE_VBO

void VBO_UnBind( void )
{
	tess.vbo_dfw_world = nullptr;
	tess.vbo_model = nullptr;
	tess.ibo_model = nullptr;
	tess.vbo_model_skinned = qfalse;
	tess.vbo_model_bones_offset = 0;
	tess.multiDrawPrimitives = 0;
}

void VBO_Flush( void )
{
	if ( tess.vbo_dfw_world != nullptr || tess.vbo_model != nullptr )
	{
		RB_EndSurface();
		RB_BeginSurface( tess.shader, tess.fogNum, tess.cubemapIndex );
	}
}

static void vk_release_model_vbo( uint32_t index )
{
	if ( !tr.vbos[index] )
		return;

	vk_destroy_buffer_memory( &tr.vbos[index]->buffer, &tr.vbos[index]->allocation );
	vk_destroy_buffer_memory( &tr.vbos[index]->staging.buffer, &tr.vbos[index]->staging.allocation );
}

static void vk_release_model_ibo( uint32_t index )
{
	if ( !tr.ibos[index] )
		return;

	vk_destroy_buffer_memory( &tr.ibos[index]->buffer, &tr.ibos[index]->allocation );
	vk_destroy_buffer_memory( &tr.ibos[index]->staging.buffer, &tr.ibos[index]->staging.allocation );
}

void vk_release_model_vbo( void )
{
	uint32_t i;

	vk_flush_staging_buffer( qfalse );

	for ( i = 0; i < (uint32_t)tr.numVBOs; i++ ) {
		vk_release_model_vbo( i );
	}

	for ( i = 0; i < (uint32_t)tr.numIBOs; i++ ) {
		vk_release_model_ibo( i );
	}

	tr.numVBOs = 0;
	tr.numIBOs = 0;
	vk.model_vbo_generation++;
}

IBO_t *R_CreateIBO( const char *name, const byte *vbo_data, int vbo_size )
{
	VkBufferCreateInfo desc;
	VkBuffer staging_vertex_buffer;
	VmaAllocation staging_allocation = VK_NULL_HANDLE;
	VkCommandBuffer command_buffer;
	VkBufferCopy copyRegion[1];
	void *data = nullptr;

	IBO_t *ibo;

	if ( tr.numIBOs == MAX_VBOS ) {
		Com_Error( ERR_DROP, "R_CreateIBO: MAX_VBOS hit" );
	}
	vk_release_model_ibo( tr.numIBOs );

	ibo = tr.ibos[tr.numIBOs] = (IBO_t *)R_Hunk_Alloc( sizeof( *ibo ), h_low );

	if ( vk.device == VK_NULL_HANDLE ) {
		tr.numIBOs++;
		ibo->size = vbo_size;
		return ibo;
	}

	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	desc.queueFamilyIndexCount = 0;
	desc.pQueueFamilyIndices = nullptr;

	desc.size = vbo_size;
	desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_DEVICE, &tr.ibos[tr.numIBOs]->buffer,
			&tr.ibos[tr.numIBOs]->allocation, nullptr, "static IBO" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate a static IBO" );
		return nullptr;
	}

	vk_staging_note( va( "IBO %s", name ), vbo_size );

	if ( !vk_stage_buffer_copy( tr.ibos[tr.numIBOs]->buffer, vbo_data, vbo_size ) )
	{
		desc.size = vbo_size;
		desc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &staging_vertex_buffer,
				&staging_allocation, &data, "ibo staging vertex" ) ) {
			Com_Error( ERR_DROP, "Vulkan: could not allocate a staging buffer" );
			return nullptr;
		}

		memcpy( data, vbo_data, vbo_size );

		command_buffer = vk_begin_command_buffer();
		copyRegion[0].srcOffset = 0;
		copyRegion[0].dstOffset = 0;
		copyRegion[0].size = vbo_size;
		vkCmdCopyBuffer( command_buffer, staging_vertex_buffer, tr.ibos[tr.numIBOs]->buffer, 1, &copyRegion[0] );
		vk_end_command_buffer( command_buffer, __func__ );

		vk_destroy_buffer_memory( &staging_vertex_buffer, &staging_allocation );
	}

	VK_SET_OBJECT_NAME( tr.ibos[tr.numIBOs]->buffer, va( "static IBO %s", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );

	tr.numIBOs++;

	ibo->size = vbo_size;
	return ibo;
}

VBO_t *R_CreateVBO( const char *name, const byte *vbo_data, int vbo_size )
{
	VkBufferCreateInfo desc;
	VkBuffer staging_vertex_buffer;
	VmaAllocation staging_allocation = VK_NULL_HANDLE;
	VkCommandBuffer command_buffer;
	VkBufferCopy copyRegion[1];
	void *data = nullptr;

	VBO_t *vbo;

	if ( tr.numVBOs == MAX_VBOS ) {
		Com_Error( ERR_DROP, "R_CreateVBO: MAX_VBOS hit" );
	}

	vk_release_model_vbo( tr.numVBOs );

	vbo = tr.vbos[tr.numVBOs] = (VBO_t *)R_Hunk_Alloc( sizeof( *vbo ), h_low );

	if ( vk.device == VK_NULL_HANDLE ) {
		vbo->index = tr.numVBOs++;
		vbo->index++;
		vbo->size = vbo_size;
		return vbo;
	}

	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	desc.queueFamilyIndexCount = 0;
	desc.pQueueFamilyIndices = nullptr;

	desc.size = vbo_size;
	desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_DEVICE, &tr.vbos[tr.numVBOs]->buffer,
			&tr.vbos[tr.numVBOs]->allocation, nullptr, "static VBO" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate a static VBO" );
		return nullptr;
	}

	vk_staging_note( va( "VBO %s", name ), vbo_size );

	if ( !vk_stage_buffer_copy( tr.vbos[tr.numVBOs]->buffer, vbo_data, vbo_size ) )
	{
		desc.size = vbo_size;
		desc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &staging_vertex_buffer,
				&staging_allocation, &data, "vbo staging vertex" ) ) {
			Com_Error( ERR_DROP, "Vulkan: could not allocate a staging buffer" );
			return nullptr;
		}

		memcpy( data, vbo_data, vbo_size );

		command_buffer = vk_begin_command_buffer();
		copyRegion[0].srcOffset = 0;
		copyRegion[0].dstOffset = 0;
		copyRegion[0].size = vbo_size;
		vkCmdCopyBuffer( command_buffer, staging_vertex_buffer, tr.vbos[tr.numVBOs]->buffer, 1, &copyRegion[0] );
		vk_end_command_buffer( command_buffer, __func__ );

		vk_destroy_buffer_memory( &staging_vertex_buffer, &staging_allocation );
	}

	VK_SET_OBJECT_NAME( tr.vbos[tr.numVBOs]->buffer, va( "static VBO[%d] %s", tr.numVBOs, name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );

	vbo->index = tr.numVBOs++;
	vbo->index++;
	vbo->size = vbo_size;
	return vbo;
}

VBO_t *R_CreateDynamicVBO( const char *name, int size )
{
	VkBufferCreateInfo desc;
	VBO_t *vbo;
	void *mapped = nullptr;

	if ( tr.numVBOs == MAX_VBOS ) {
		Com_Error( ERR_DROP, "R_CreateDynamicVBO: MAX_VBOS hit" );
	}

	vk_release_model_vbo( tr.numVBOs );
	vbo = tr.vbos[tr.numVBOs] = (VBO_t *)R_Hunk_Alloc( sizeof( *vbo ), h_low );

	Com_Memset( &desc, 0, sizeof( desc ) );
	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.size = size;
	desc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_DEVICE, &vbo->buffer,
			&vbo->allocation, nullptr, "dynamic VBO" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate a dynamic VBO" );
		return nullptr;
	}

	desc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &vbo->staging.buffer,
			&vbo->staging.allocation, &mapped, "dynamic VBO staging" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate dynamic VBO staging" );
		return nullptr;
	}

	vbo->mapped = mapped;
	vbo->size = size;
	vbo->index = tr.numVBOs++;
	vbo->index++;

	VK_SET_OBJECT_NAME( vbo->buffer, va( "dynamic VBO %s", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );
	VK_SET_OBJECT_NAME( vbo->staging.buffer, va( "staging VBO %s", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );

	return vbo;
}

IBO_t *R_CreateDynamicIBO( const char *name, int size )
{
	VkBufferCreateInfo desc;
	IBO_t *ibo;
	void *mapped = nullptr;

	if ( tr.numIBOs == MAX_VBOS ) {
		Com_Error( ERR_DROP, "R_CreateDynamicIBO: MAX_IBOS hit" );
	}

	vk_release_model_ibo( tr.numIBOs );
	ibo = tr.ibos[tr.numIBOs] = (IBO_t *)R_Hunk_Alloc( sizeof( *ibo ), h_low );

	Com_Memset( &desc, 0, sizeof( desc ) );
	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = nullptr;
	desc.flags = 0;
	desc.size = size;
	desc.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_DEVICE, &ibo->buffer,
			&ibo->allocation, nullptr, "dynamic IBO" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate a dynamic IBO" );
		return nullptr;
	}

	desc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &ibo->staging.buffer,
			&ibo->staging.allocation, &mapped, "dynamic IBO staging" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate dynamic IBO staging" );
		return nullptr;
	}

	ibo->mapped = mapped;
	ibo->size = size;
	tr.numIBOs++;

	VK_SET_OBJECT_NAME( ibo->buffer, va( "dynamic IBO %s", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );
	VK_SET_OBJECT_NAME( ibo->staging.buffer, va( "staging IBO %s", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );

	return ibo;
}

void R_UpdateDynamicBuffer( VkBuffer dstBuffer, VkBuffer srcBuffer, VkDeviceSize offset, VkDeviceSize size )
{
	VkCommandBuffer cmd = vk_begin_command_buffer();

	VkBufferCopy region;
	region.srcOffset = offset;
	region.dstOffset = offset;
	region.size      = size;

	vkCmdCopyBuffer( cmd, srcBuffer, dstBuffer, 1, &region );

	vk_end_command_buffer( cmd, __func__ );
}

int get_mdxm_stride( void ) {
	if ( !vk.ghoul2_vbo_stride )
		vk.ghoul2_vbo_stride = sizeof(vec4_t) * 3 + sizeof(vec2_t) + 8;
	return vk.ghoul2_vbo_stride;
}

int get_mdv_stride( void ) {
	if ( !vk.mdv_vbo_stride )
		vk.mdv_vbo_stride = sizeof(vec4_t) * 3 + sizeof(vec2_t);
	return vk.mdv_vbo_stride;
}

#endif // USE_VBO
