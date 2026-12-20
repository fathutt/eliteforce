/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure helpers for Vulkan physical device ranking, blur-chain mip dimensions,
// and tone-map readback pixel luminance decoding (FND-121). Kept free of
// renderer globals so unit tests can exercise them without a GPU.

#ifndef VK_DEVICE_PICK_H
#define VK_DEVICE_PICK_H

#include "volk.h"

#include <cmath>
#include <cstdint>
#include <cstring>

static inline int vk_physical_device_rank( VkPhysicalDeviceType type, int prefer_mode )
{
	if ( prefer_mode == -2 ) {
		switch ( type ) {
			case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 4;
			case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   return 3;
			case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    return 2;
			case VK_PHYSICAL_DEVICE_TYPE_OTHER:          return 1;
			case VK_PHYSICAL_DEVICE_TYPE_CPU:            return 0;
			default:                                     return 0;
		}
	}

	switch ( type ) {
		case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   return 4;
		case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
		case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    return 2;
		case VK_PHYSICAL_DEVICE_TYPE_OTHER:          return 1;
		case VK_PHYSICAL_DEVICE_TYPE_CPU:            return 0;
		default:                                     return 0;
	}
}

// Writes indices 0..count-1 into out_order in the order vk_create_device
// should try them:
// - requested_index >= 0 (in range): try requested_index first, then fall back
//   to the remaining devices in DISCRETE > INTEGRATED > VIRTUAL > OTHER > CPU order.
// - requested_index == -2: prefer INTEGRATED > DISCRETE > VIRTUAL > OTHER > CPU.
// - otherwise (-1 / out of range): DISCRETE > INTEGRATED > VIRTUAL > OTHER > CPU.
// Ties preserve enumeration order.
static inline void vk_order_physical_devices( const VkPhysicalDeviceType *types, uint32_t count,
	int requested_index, uint32_t *out_order )
{
	uint32_t i, j;
	const bool has_explicit = ( requested_index >= 0 && (uint32_t)requested_index < count );
	const int prefer_mode = ( requested_index == -2 ) ? -2 : -1;

	for ( i = 0; i < count; i++ ) {
		out_order[i] = i;
	}

	// Insertion sort keeps enumeration order on equal ranks and needs no heap.
	for ( i = 1; i < count; i++ ) {
		const uint32_t idx = out_order[i];
		const int rank = vk_physical_device_rank( types[idx], prefer_mode );
		j = i;
		while ( j > 0 && vk_physical_device_rank( types[out_order[j - 1]], prefer_mode ) < rank ) {
			out_order[j] = out_order[j - 1];
			j--;
		}
		out_order[j] = idx;
	}

	if ( has_explicit ) {
		const uint32_t wanted = (uint32_t)requested_index;
		for ( i = 0; i < count; i++ ) {
			if ( out_order[i] == wanted ) {
				for ( j = i; j > 0; j-- ) {
					out_order[j] = out_order[j - 1];
				}
				out_order[0] = wanted;
				break;
			}
		}
	}
}

// Extent for image `image_index` of a blur chain whose image 0 has size `base`
// and where each horizontal/vertical pair halves the extent, clamped to >= 1.
static inline uint32_t vk_blur_mip_extent( uint32_t base, uint32_t image_index )
{
	uint32_t extent = ( base > 1u ) ? base : 1u;
	if ( image_index > 0u ) {
		const uint32_t shift = ( ( image_index - 1u ) / 2u ) + 1u;
		extent = ( shift >= 32u ) ? 1u : ( extent >> shift );
		if ( extent < 1u ) {
			extent = 1u;
		}
	}
	return extent;
}

// IEEE-754 binary16 (half float) to binary32 (float).
static inline float vk_half_to_float( uint16_t h )
{
	const uint32_t sign = (uint32_t)( h & 0x8000u ) << 16;
	const uint32_t exp = ( h >> 10 ) & 0x1fu;
	const uint32_t mant = h & 0x3ffu;
	uint32_t bits;
	float out;

	if ( exp == 0 ) {
		bits = sign;
	} else if ( exp == 31 ) {
		bits = ( mant != 0 ) ? ( sign | 0x7fc00000u | ( mant << 13 ) ) : ( sign | 0x7f800000u );
	} else {
		bits = sign | ( ( exp + 112u ) << 23 ) | ( mant << 13 );
	}

	std::memcpy( &out, &bits, sizeof( out ) );
	return out;
}

// Bytes per pixel for formats handled by vk_decode_rgb_pixel; 0 if unknown.
static inline uint32_t vk_format_bytes_per_pixel( VkFormat format )
{
	switch ( format ) {
		case VK_FORMAT_R16G16B16A16_SFLOAT:
		case VK_FORMAT_R16G16B16A16_UNORM:
			return 8u;
		case VK_FORMAT_R8G8B8A8_UNORM:
		case VK_FORMAT_R8G8B8A8_SRGB:
		case VK_FORMAT_B8G8R8A8_UNORM:
		case VK_FORMAT_B8G8R8A8_SRGB:
		case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
		case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
			return 4u;
		case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
			return 2u;
		default:
			return 0u;
	}
}

// Decodes one colour-buffer readback pixel into linear RGB components.
// Returns false for formats whose byte layout is not handled.
static inline bool vk_decode_rgb_pixel( VkFormat format, const uint8_t *slot,
	float *out_r, float *out_g, float *out_b )
{
	float r = 0.0f, g = 0.0f, b = 0.0f;

	if ( !slot || !out_r || !out_g || !out_b ) {
		return false;
	}

	switch ( format ) {
		case VK_FORMAT_R16G16B16A16_SFLOAT: {
			uint16_t h[3];
			std::memcpy( h, slot, sizeof( h ) );
			r = vk_half_to_float( h[0] );
			g = vk_half_to_float( h[1] );
			b = vk_half_to_float( h[2] );
			break;
		}
		case VK_FORMAT_R16G16B16A16_UNORM: {
			uint16_t u[3];
			std::memcpy( u, slot, sizeof( u ) );
			r = (float)u[0] / 65535.0f;
			g = (float)u[1] / 65535.0f;
			b = (float)u[2] / 65535.0f;
			break;
		}
		case VK_FORMAT_R8G8B8A8_UNORM:
		case VK_FORMAT_R8G8B8A8_SRGB:
			r = (float)slot[0] / 255.0f;
			g = (float)slot[1] / 255.0f;
			b = (float)slot[2] / 255.0f;
			break;
		case VK_FORMAT_B8G8R8A8_UNORM:
		case VK_FORMAT_B8G8R8A8_SRGB:
			b = (float)slot[0] / 255.0f;
			g = (float)slot[1] / 255.0f;
			r = (float)slot[2] / 255.0f;
			break;
		case VK_FORMAT_A2B10G10R10_UNORM_PACK32: {
			uint32_t p;
			std::memcpy( &p, slot, sizeof( p ) );
			r = (float)( p & 0x3ffu ) / 1023.0f;
			g = (float)( ( p >> 10 ) & 0x3ffu ) / 1023.0f;
			b = (float)( ( p >> 20 ) & 0x3ffu ) / 1023.0f;
			break;
		}
		case VK_FORMAT_A2R10G10B10_UNORM_PACK32: {
			uint32_t p;
			std::memcpy( &p, slot, sizeof( p ) );
			b = (float)( p & 0x3ffu ) / 1023.0f;
			g = (float)( ( p >> 10 ) & 0x3ffu ) / 1023.0f;
			r = (float)( ( p >> 20 ) & 0x3ffu ) / 1023.0f;
			break;
		}
		case VK_FORMAT_B4G4R4A4_UNORM_PACK16: {
			uint16_t p;
			std::memcpy( &p, slot, sizeof( p ) );
			r = (float)( ( p >> 4 ) & 0xfu ) / 15.0f;
			g = (float)( ( p >> 8 ) & 0xfu ) / 15.0f;
			b = (float)( ( p >> 12 ) & 0xfu ) / 15.0f;
			break;
		}
		default:
			return false;
	}

	*out_r = r;
	*out_g = g;
	*out_b = b;
	return true;
}

static inline uint8_t vk_float_to_unorm8( float v )
{
	if ( !( v > 0.0f ) ) {
		return 0u;
	}
	if ( v >= 1.0f ) {
		return 255u;
	}
	return (uint8_t)( v * 255.0f + 0.5f );
}

// Unpacks a top-down linear Vulkan capture/staging image into a bottom-up
// tightly-packed 24-bit RGB buffer (3 bytes/pixel, bottom row first, matching
// vk_read_pixels and screenshot callers). Returns true for explicitly handled
// formats; unknown formats fall back to copying the first 3 bytes per 4-byte
// pixel and return false.
static inline bool vk_unpack_capture_rgb24( VkFormat format,
	const uint8_t *src, size_t row_pitch,
	uint32_t width, uint32_t height, uint8_t *dst_bottom_up )
{
	if ( !src || !dst_bottom_up || width == 0u || height == 0u ) {
		return false;
	}

	const size_t dst_stride = (size_t)width * 3u;
	uint8_t *dst_row = dst_bottom_up + dst_stride * (size_t)( height - 1u );
	const uint8_t *src_row = src;
	bool known = true;

	for ( uint32_t y = 0u; y < height; ++y ) {
		switch ( format ) {
			case VK_FORMAT_R8G8B8A8_UNORM:
			case VK_FORMAT_R8G8B8A8_SRGB:
				for ( uint32_t x = 0u; x < width; ++x ) {
					dst_row[x * 3u + 0u] = src_row[x * 4u + 0u];
					dst_row[x * 3u + 1u] = src_row[x * 4u + 1u];
					dst_row[x * 3u + 2u] = src_row[x * 4u + 2u];
				}
				break;

			case VK_FORMAT_B8G8R8A8_UNORM:
			case VK_FORMAT_B8G8R8A8_SNORM:
			case VK_FORMAT_B8G8R8A8_UINT:
			case VK_FORMAT_B8G8R8A8_SINT:
			case VK_FORMAT_B8G8R8A8_SRGB:
				for ( uint32_t x = 0u; x < width; ++x ) {
					dst_row[x * 3u + 0u] = src_row[x * 4u + 2u];
					dst_row[x * 3u + 1u] = src_row[x * 4u + 1u];
					dst_row[x * 3u + 2u] = src_row[x * 4u + 0u];
				}
				break;

			case VK_FORMAT_B4G4R4A4_UNORM_PACK16:
				for ( uint32_t x = 0u; x < width; ++x ) {
					uint16_t p;
					std::memcpy( &p, src_row + (size_t)x * 2u, sizeof( p ) );
					dst_row[x * 3u + 0u] = (uint8_t)( ( ( p >> 4 ) & 0xFu ) * 17u );
					dst_row[x * 3u + 1u] = (uint8_t)( ( ( p >> 8 ) & 0xFu ) * 17u );
					dst_row[x * 3u + 2u] = (uint8_t)( ( ( p >> 12 ) & 0xFu ) * 17u );
				}
				break;

			case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
				for ( uint32_t x = 0u; x < width; ++x ) {
					uint32_t p;
					std::memcpy( &p, src_row + (size_t)x * 4u, sizeof( p ) );
					const uint32_t r10 = p & 0x3FFu;
					const uint32_t g10 = ( p >> 10 ) & 0x3FFu;
					const uint32_t b10 = ( p >> 20 ) & 0x3FFu;
					dst_row[x * 3u + 0u] = (uint8_t)( ( r10 * 255u + 511u ) / 1023u );
					dst_row[x * 3u + 1u] = (uint8_t)( ( g10 * 255u + 511u ) / 1023u );
					dst_row[x * 3u + 2u] = (uint8_t)( ( b10 * 255u + 511u ) / 1023u );
				}
				break;

			case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
				for ( uint32_t x = 0u; x < width; ++x ) {
					uint32_t p;
					std::memcpy( &p, src_row + (size_t)x * 4u, sizeof( p ) );
					const uint32_t b10 = p & 0x3FFu;
					const uint32_t g10 = ( p >> 10 ) & 0x3FFu;
					const uint32_t r10 = ( p >> 20 ) & 0x3FFu;
					dst_row[x * 3u + 0u] = (uint8_t)( ( r10 * 255u + 511u ) / 1023u );
					dst_row[x * 3u + 1u] = (uint8_t)( ( g10 * 255u + 511u ) / 1023u );
					dst_row[x * 3u + 2u] = (uint8_t)( ( b10 * 255u + 511u ) / 1023u );
				}
				break;

			case VK_FORMAT_R16G16B16A16_UNORM:
				for ( uint32_t x = 0u; x < width; ++x ) {
					uint16_t u[4];
					std::memcpy( u, src_row + (size_t)x * 8u, sizeof( u ) );
					dst_row[x * 3u + 0u] = (uint8_t)( ( (uint32_t)u[0] * 255u + 32767u ) / 65535u );
					dst_row[x * 3u + 1u] = (uint8_t)( ( (uint32_t)u[1] * 255u + 32767u ) / 65535u );
					dst_row[x * 3u + 2u] = (uint8_t)( ( (uint32_t)u[2] * 255u + 32767u ) / 65535u );
				}
				break;

			case VK_FORMAT_R16G16B16A16_SFLOAT:
				for ( uint32_t x = 0u; x < width; ++x ) {
					uint16_t h[4];
					std::memcpy( h, src_row + (size_t)x * 8u, sizeof( h ) );
					dst_row[x * 3u + 0u] = vk_float_to_unorm8( vk_half_to_float( h[0] ) );
					dst_row[x * 3u + 1u] = vk_float_to_unorm8( vk_half_to_float( h[1] ) );
					dst_row[x * 3u + 2u] = vk_float_to_unorm8( vk_half_to_float( h[2] ) );
				}
				break;

			default:
				known = false;
				for ( uint32_t x = 0u; x < width; ++x ) {
					dst_row[x * 3u + 0u] = src_row[x * 4u + 0u];
					dst_row[x * 3u + 1u] = src_row[x * 4u + 1u];
					dst_row[x * 3u + 2u] = src_row[x * 4u + 2u];
				}
				break;
		}

		if ( y + 1u < height ) {
			dst_row -= dst_stride;
		}
		src_row += row_pitch;
	}

	return known;
}

// Decodes one colour-buffer readback pixel into Rec. 709 linear luminance.
// Returns false for formats whose byte layout is not handled.
static inline bool vk_decode_luminance_pixel( VkFormat format, const uint8_t *slot, float *out_lum )
{
	float r = 0.0f, g = 0.0f, b = 0.0f;
	if ( !out_lum || !vk_decode_rgb_pixel( format, slot, &r, &g, &b ) ) {
		return false;
	}
	*out_lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
	return true;
}

typedef enum {
	VK_ACQUIRE_OK,          // image acquired; semaphore will be signalled
	VK_ACQUIRE_SUBOPTIMAL,  // image acquired; semaphore will be signalled; recreate after present
	VK_ACQUIRE_SKIP_FRAME,  // VK_TIMEOUT / VK_NOT_READY: no image acquired, semaphore NOT signalled
	VK_ACQUIRE_RETRY_SWAPCHAIN, // VK_ERROR_OUT_OF_DATE_KHR on first try
	VK_ACQUIRE_FATAL        // unrecoverable error or out-of-range image index
} vk_acquire_action_t;

// Classifies vkAcquireNextImageKHR result so VK_TIMEOUT / VK_NOT_READY are
// never mistaken for a signalled acquire (FND-73).
static inline vk_acquire_action_t vk_classify_acquire_result( VkResult res,
	uint32_t image_index, uint32_t image_count, bool already_retried )
{
	switch ( res ) {
		case VK_SUCCESS:
			return ( image_index < image_count ) ? VK_ACQUIRE_OK : VK_ACQUIRE_FATAL;
		case VK_SUBOPTIMAL_KHR:
			return ( image_index < image_count ) ? VK_ACQUIRE_SUBOPTIMAL : VK_ACQUIRE_FATAL;
		case VK_TIMEOUT:
		case VK_NOT_READY:
			return VK_ACQUIRE_SKIP_FRAME;
		case VK_ERROR_OUT_OF_DATE_KHR:
			return already_retried ? VK_ACQUIRE_FATAL : VK_ACQUIRE_RETRY_SWAPCHAIN;
		default:
			return VK_ACQUIRE_FATAL;
	}
}

#endif // VK_DEVICE_PICK_H
